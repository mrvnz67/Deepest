#include "compat.hpp"

#include "gt_http.hpp"

#include <android/log.h>

#include <cstdarg>
#include <cstdio>
#include <mutex>

namespace {

std::mutex gPathMtx;
std::string gFilesDir;
std::string gCacheDir;
std::pair<int, int> gScreenSize{1280, 720};

std::mutex gDiProxyMtx;
std::string gDiProxy;

}  // namespace

namespace di {

void DiSetPaths(const std::string& filesDir, const std::string& cacheDir) {
    std::lock_guard<std::mutex> lk(gPathMtx);
    gFilesDir = filesDir;
    gCacheDir = cacheDir;
}

const std::string& DiFilesDir() {
    return gFilesDir;
}

const std::string& DiCacheDir() {
    return gCacheDir;
}

void DiSetScreenSize(int w, int h) {
    if (w > 0 && h > 0) gScreenSize = { w, h };
}

std::pair<int, int> DiScreenSize() { return gScreenSize; }

uint64_t DiMonotonicMs() {
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

bool DiHttpRequest(const char* url, const char* method, const char* body, int* statusOut, std::string* bodyOut) {
    if (!url || !*url) return false;
    di::multibot::HttpClient client;
    std::vector<std::pair<std::string, std::string>> headers;
    if (body && *body) headers.emplace_back("Content-Type", "application/json");
    std::string m = method ? method : "GET";
    for (char& c : m) c = (char)toupper((unsigned char)c);
    di::multibot::HttpResponse resp = (m == "POST") ? client.Post(url, body ? body : "", headers)
                                                     : client.Get(url, headers);
    if (statusOut) *statusOut = resp.ok ? resp.status : 0;
    if (bodyOut) *bodyOut = resp.body;
    return resp.ok && resp.status >= 200 && resp.status < 400;
}

void SetDiHttpProxy(const char* proxy) {
    std::lock_guard<std::mutex> lk(gDiProxyMtx);
    gDiProxy = proxy ? proxy : "";
    di::multibot::SetGlobalHttpProxy(gDiProxy.c_str());
}

std::string GetDiHttpProxy() {
    std::lock_guard<std::mutex> lk(gDiProxyMtx);
    return gDiProxy;
}

}  // namespace di

void DeepestInfoLog(const char* fmt, ...) {
    char buf[2048];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    __android_log_print(ANDROID_LOG_INFO, "Deepest", "%s", buf);
}
