#pragma once
#include <jni.h>

#include <string>
#include <utility>
#include <vector>

namespace di::android {

struct HttpResult {
    bool ok = false;
    int status = 0;
    std::string error;
    std::string body;
    std::vector<std::pair<std::string, std::string>> headers;
};

void JniSetVm(JavaVM* vm);
void JniCacheClasses(JNIEnv* env);
HttpResult HttpRequest(const std::string& method, const std::string& url,
                       const std::vector<std::pair<std::string, std::string>>& headers,
                       const std::string& body, const std::string& proxy);
std::string FromJString(JNIEnv* env, jstring s);
jstring ToJString(JNIEnv* env, const std::string& s);

}  // namespace di::android
