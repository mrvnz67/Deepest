#pragma once
#include <string>
#include <utility>
#include <vector>

namespace di::multibot {

struct HttpResponse {
    bool ok = false;
    int status = 0;
    std::string body;
    std::string error;
    std::vector<std::pair<std::string, std::string>> headers;

    std::string Header(const std::string& name) const;
};

struct HttpCookie {
    std::string name;
    std::string value;
    std::string domain;
    std::string path;
};

class HttpClient {
public:
    HttpClient();
    ~HttpClient();

    HttpClient(const HttpClient&) = delete;
    HttpClient& operator=(const HttpClient&) = delete;

    HttpResponse Get(const std::string& url,
                     const std::vector<std::pair<std::string, std::string>>& headers = {});
    HttpResponse Post(const std::string& url, const std::string& body,
                      const std::vector<std::pair<std::string, std::string>>& headers = {});

    void ClearCookies() { cookies_.clear(); }
    void SetProxy(const std::string& proxy) { proxy_ = proxy; }

private:
    HttpResponse Request(const wchar_t* method, const std::string& url, const std::string& body,
                         const std::vector<std::pair<std::string, std::string>>& headers);
    std::string CookieHeaderFor(const std::string& url) const;
    void StoreCookies(const std::string& url, const HttpResponse& resp);
    void* session_ = nullptr;
    std::string proxy_;
    std::vector<HttpCookie> cookies_;
};

std::string UrlEncode(const std::string& value);
std::wstring Utf8ToWide(const std::string& s);
std::string WideToUtf8(const std::wstring& s);

}  // namespace di::multibot
