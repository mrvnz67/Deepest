#pragma once

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <strings.h>
#include <sys/stat.h>

namespace di {

struct ItemInfoFull;
bool ItemDbInfo(uint32_t id, ItemInfoFull* out);
bool ItemDbType(uint32_t id, uint8_t* out);
const char* ItemDbTypeName(uint8_t t);

void DiSetPaths(const std::string& filesDir, const std::string& cacheDir);
const std::string& DiFilesDir();
const std::string& DiCacheDir();
void DiSetScreenSize(int w, int h);
std::pair<int, int> DiScreenSize();
uint64_t DiMonotonicMs();

bool DiHttpRequest(const char* url, const char* method, const char* body, int* statusOut, std::string* bodyOut);
void SetDiHttpProxy(const char* proxy);
std::string GetDiHttpProxy();

}  // namespace di

void DeepestInfoLog(const char* fmt, ...);

namespace di::multibot {
void SetGlobalHttpProxy(const char* proxy);
std::string GetGlobalHttpProxy();
}

#ifndef _WIN32
#ifndef MAX_PATH
#define MAX_PATH 512
#endif
typedef uint32_t DWORD;
#ifndef INVALID_FILE_ATTRIBUTES
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)
#endif
#ifndef FILE_ATTRIBUTE_DIRECTORY
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#endif
#ifndef SM_CXSCREEN
#define SM_CXSCREEN 0
#define SM_CYSCREEN 1
#endif

inline uint64_t GetTickCount64() {
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

inline DWORD GetEnvironmentVariableA(const char* name, char* out, size_t cap) {
    if (!name || !out || cap == 0) return 0;
    std::string value;
    if (std::strcmp(name, "LOCALAPPDATA") == 0) value = di::DiFilesDir();
    else if (std::strcmp(name, "TEMP") == 0 || std::strcmp(name, "TMP") == 0) value = di::DiCacheDir();
    else return 0;
    if (value.empty()) return 0;
    size_t n = value.size();
    if (n >= cap) n = cap - 1;
    std::memcpy(out, value.data(), n);
    out[n] = 0;
    return static_cast<DWORD>(n);
}

inline DWORD GetFileAttributesA(const char* path) {
    if (!path || !*path) return INVALID_FILE_ATTRIBUTES;
    struct stat st{};
    if (stat(path, &st) != 0) return INVALID_FILE_ATTRIBUTES;
    if (S_ISDIR(st.st_mode)) return FILE_ATTRIBUTE_DIRECTORY;
    return 0x80;
}

inline int GetSystemMetrics(int index) {
    auto sz = di::DiScreenSize();
    if (index == SM_CXSCREEN) return sz.first;
    if (index == SM_CYSCREEN) return sz.second;
    return 0;
}
#endif

#ifndef _TRUNCATE
#define _TRUNCATE ((size_t)-1)
#endif

#ifndef _stricmp
#define _stricmp strcasecmp
#endif
#ifndef _strnicmp
#define _strnicmp strncasecmp
#endif

#ifndef fopen_s
#define fopen_s(ppf, path, mode) (((*(ppf) = std::fopen((path), (mode))) != nullptr) ? 0 : 1)
#endif

#ifndef _snprintf_s
#define _snprintf_s(buf, sz, tr, ...) std::snprintf((buf), (sz), __VA_ARGS__)
#endif
