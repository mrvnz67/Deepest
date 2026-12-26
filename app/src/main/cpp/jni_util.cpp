#include "jni_util.hpp"

#include <android/log.h>

#include <mutex>

namespace di::android {

namespace {

JavaVM* gVm = nullptr;
jclass gHttpClass = nullptr;
jmethodID gHttpMethod = nullptr;
std::mutex gCacheMtx;

void AppendUtf8(std::string& out, unsigned int cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

}  // namespace

void JniSetVm(JavaVM* vm) { gVm = vm; }

void JniCacheClasses(JNIEnv* env) {
    std::lock_guard<std::mutex> lk(gCacheMtx);
    if (gHttpClass || !env) return;
    jclass local = env->FindClass("com/deepest/app/HttpBridge");
    if (!local) {
        env->ExceptionClear();
        __android_log_print(ANDROID_LOG_ERROR, "Deepest", "HttpBridge class not found");
        return;
    }
    gHttpClass = static_cast<jclass>(env->NewGlobalRef(local));
    env->DeleteLocalRef(local);
    if (gHttpClass) {
        gHttpMethod = env->GetStaticMethodID(gHttpClass, "request",
            "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;");
        if (!gHttpMethod) {
            env->ExceptionClear();
            __android_log_print(ANDROID_LOG_ERROR, "Deepest", "HttpBridge.request method not found");
        }
    }
}

std::string FromJString(JNIEnv* env, jstring s) {
    if (!env || !s) return {};
    const jsize len = env->GetStringLength(s);
    const jchar* chars = env->GetStringChars(s, nullptr);
    if (!chars) return {};
    std::string out;
    out.reserve((size_t)len * 2);
    for (jsize i = 0; i < len; ++i) {
        unsigned int cp = chars[i];
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < len) {
            unsigned int lo = chars[i + 1];
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                ++i;
            }
        }
        AppendUtf8(out, cp);
    }
    env->ReleaseStringChars(s, chars);
    return out;
}

jstring ToJString(JNIEnv* env, const std::string& s) {
    if (!env) return nullptr;
    std::u16string utf16;
    utf16.reserve(s.size());
    auto decode = [&](size_t i, unsigned int& cp, int& extra) -> bool {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) { cp = c; extra = 0; return true; }
        if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
            cp = ((c & 0x1F) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3F);
            extra = 1;
            return true;
        }
        if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) {
            cp = ((c & 0x0F) << 12) | ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 6) |
                 (static_cast<unsigned char>(s[i + 2]) & 0x3F);
            extra = 2;
            return true;
        }
        if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) {
            cp = ((c & 0x07) << 18) | ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 12) |
                 ((static_cast<unsigned char>(s[i + 2]) & 0x3F) << 6) |
                 (static_cast<unsigned char>(s[i + 3]) & 0x3F);
            extra = 3;
            return true;
        }
        cp = 0xFFFD;
        extra = 0;
        return true;
    };
    for (size_t i = 0; i < s.size();) {
        unsigned int cp = 0;
        int extra = 0;
        decode(i, cp, extra);
        i += (size_t)extra + 1;
        if (cp <= 0xFFFF) {
            utf16.push_back(static_cast<char16_t>(cp));
        } else {
            cp -= 0x10000;
            utf16.push_back(static_cast<char16_t>(0xD800 + (cp >> 10)));
            utf16.push_back(static_cast<char16_t>(0xDC00 + (cp & 0x3FF)));
        }
    }
    return env->NewString(reinterpret_cast<const jchar*>(utf16.data()), static_cast<jsize>(utf16.size()));
}

HttpResult HttpRequest(const std::string& method, const std::string& url,
                       const std::vector<std::pair<std::string, std::string>>& headers,
                       const std::string& body, const std::string& proxy) {
    HttpResult out;
    if (!gVm) {
        out.error = "jni vm not initialized";
        return out;
    }
    JNIEnv* env = nullptr;
    bool detach = false;
    jint envRes = gVm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
    if (envRes == JNI_EDETACHED) {
        if (gVm->AttachCurrentThread(&env, nullptr) != 0 || !env) {
            out.error = "jni attach failed";
            return out;
        }
        detach = true;
    } else if (envRes != JNI_OK || !env) {
        out.error = "jni env unavailable";
        return out;
    }
    if (!gHttpClass || !gHttpMethod) {
        JniCacheClasses(env);
    }
    if (!gHttpClass || !gHttpMethod) {
        if (detach) gVm->DetachCurrentThread();
        out.error = "android http bridge unavailable";
        return out;
    }

    std::string headerBlob;
    for (const auto& h : headers) {
        headerBlob += h.first;
        headerBlob.push_back('\t');
        headerBlob += h.second;
        headerBlob.push_back('\n');
    }

    jstring jm = ToJString(env, method);
    jstring ju = ToJString(env, url);
    jstring jh = ToJString(env, headerBlob);
    jstring jb = ToJString(env, body);
    jstring jp = ToJString(env, proxy);
    auto result = static_cast<jstring>(env->CallStaticObjectMethod(gHttpClass, gHttpMethod, jm, ju, jh, jb, jp));
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        out.error = "java http exception";
    } else if (!result) {
        out.error = "java http returned null";
    } else {
        std::string text = FromJString(env, result);
        env->DeleteLocalRef(result);
        size_t p1 = text.find('\n');
        if (p1 == std::string::npos) {
            out.error = "invalid http bridge response";
        } else {
            out.status = std::atoi(text.substr(0, p1).c_str());
            size_t p2 = text.find('\n', p1 + 1);
            if (p2 == std::string::npos) {
                out.error = text.substr(p1 + 1);
            } else {
                out.error = text.substr(p1 + 1, p2 - p1 - 1);
                size_t pos = p2 + 1;
                while (pos <= text.size()) {
                    size_t end = text.find('\n', pos);
                    if (end == std::string::npos) end = text.size();
                    std::string line = text.substr(pos, end - pos);
                    if (line.empty()) {
                        out.body = (end < text.size()) ? text.substr(end + 1) : std::string();
                        break;
                    }
                    size_t tab = line.find('\t');
                    if (tab != std::string::npos) {
                        out.headers.emplace_back(line.substr(0, tab), line.substr(tab + 1));
                    }
                    pos = end + 1;
                }
                out.ok = out.error.empty();
            }
        }
    }
    env->DeleteLocalRef(jm);
    env->DeleteLocalRef(ju);
    env->DeleteLocalRef(jh);
    env->DeleteLocalRef(jb);
    env->DeleteLocalRef(jp);
    if (detach) gVm->DetachCurrentThread();
    return out;
}

}  // namespace di::android
