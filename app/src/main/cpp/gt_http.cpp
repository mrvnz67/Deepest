#include "gt_http.hpp"

#include "jni_util.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <mutex>

namespace di::multibot {

namespace {

std::mutex gGlobalProxyMtx;
std::string gGlobalProxy;

std::string LowerAscii(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string TrimAscii(const std::string& s) {
    std::size_t a = 0;
    std::size_t b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

bool ParseHttpUrl(const std::string& url, std::string& host, std::string& path) {
    std::string rest = url;
    std::size_t scheme = rest.find("://");
    if (scheme != std::string::npos) rest.erase(0, scheme + 3);
    std::size_t slash = rest.find('/');
    host = slash == std::string::npos ? rest : rest.substr(0, slash);
    path = slash == std::string::npos ? "/" : rest.substr(slash);
    std::size_t q = path.find('?');
    if (q != std::string::npos) path.erase(q);
    std::size_t hash = path.find('#');
    if (hash != std::string::npos) path.erase(hash);
    std::size_t at = host.rfind('@');
    if (at != std::string::npos) host.erase(0, at + 1);
    std::size_t colon = host.find(':');
    if (colon != std::string::npos) host.erase(colon);
    host = LowerAscii(host);
    if (path.empty()) path = "/";
    return !host.empty();
}

bool DomainMatches(const std::string& host, const std::string& domain) {
    if (domain.empty()) return true;
    if (host == domain) return true;
    if (host.size() <= domain.size()) return false;
    if (host.compare(host.size() - domain.size(), domain.size(), domain) != 0) return false;
    return host[host.size() - domain.size() - 1] == '.';
}

}  // namespace

void SetGlobalHttpProxy(const char* proxy) {
    std::lock_guard<std::mutex> lk(gGlobalProxyMtx);
    gGlobalProxy = proxy ? proxy : "";
}

std::string GetGlobalHttpProxy() {
    std::lock_guard<std::mutex> lk(gGlobalProxyMtx);
    return gGlobalProxy;
}

std::wstring Utf8ToWide(const std::string& s) {
    return std::wstring(s.begin(), s.end());
}

std::string WideToUtf8(const std::wstring& s) {
    std::string out;
    out.reserve(s.size());
    for (wchar_t c : s) {
        if (c < 0x80) out.push_back((char)c);
        else out.push_back('?');
    }
    return out;
}

std::string HttpResponse::Header(const std::string& name) const {
    std::string want = LowerAscii(name);
    for (const auto& h : headers) {
        if (LowerAscii(h.first) == want) return h.second;
    }
    return {};
}

std::string UrlEncode(const std::string& value) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(value.size() * 3);
    for (unsigned char c : value) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(kHex[(c >> 4) & 0xF]);
            out.push_back(kHex[c & 0xF]);
        }
    }
    return out;
}

HttpClient::HttpClient() : session_(nullptr) {}
HttpClient::~HttpClient() { session_ = nullptr; }

HttpResponse HttpClient::Get(const std::string& url,
                             const std::vector<std::pair<std::string, std::string>>& headers) {
    return Request(L"GET", url, std::string(), headers);
}

HttpResponse HttpClient::Post(const std::string& url, const std::string& body,
                              const std::vector<std::pair<std::string, std::string>>& headers) {
    return Request(L"POST", url, body, headers);
}

std::string HttpClient::CookieHeaderFor(const std::string& url) const {
    std::string host, path;
    if (!ParseHttpUrl(url, host, path)) return {};
    std::string out;
    for (const auto& c : cookies_) {
        if (!DomainMatches(host, c.domain)) continue;
        if (!c.path.empty() && c.path != "/" && path.compare(0, c.path.size(), c.path) != 0) continue;
        if (!out.empty()) out += "; ";
        out += c.name + "=" + c.value;
    }
    return out;
}

void HttpClient::StoreCookies(const std::string& url, const HttpResponse& resp) {
    std::string host, path;
    if (!ParseHttpUrl(url, host, path)) return;
    for (const auto& h : resp.headers) {
        if (LowerAscii(h.first) != "set-cookie") continue;
        std::string line = h.second;
        std::size_t semi = line.find(';');
        std::string pair = TrimAscii(semi == std::string::npos ? line : line.substr(0, semi));
        std::size_t eq = pair.find('=');
        if (eq == std::string::npos || eq == 0) continue;
        HttpCookie cookie;
        cookie.name = TrimAscii(pair.substr(0, eq));
        cookie.value = TrimAscii(pair.substr(eq + 1));
        cookie.domain = host;
        cookie.path = "/";
        bool expired = cookie.value.empty();
        std::size_t pos = semi == std::string::npos ? line.size() : semi + 1;
        while (pos < line.size()) {
            std::size_t next = line.find(';', pos);
            std::string attr = TrimAscii(next == std::string::npos ? line.substr(pos) : line.substr(pos, next - pos));
            pos = next == std::string::npos ? line.size() : next + 1;
            std::size_t aeq = attr.find('=');
            std::string key = LowerAscii(TrimAscii(aeq == std::string::npos ? attr : attr.substr(0, aeq)));
            std::string val = aeq == std::string::npos ? std::string() : TrimAscii(attr.substr(aeq + 1));
            if (key == "domain" && !val.empty()) {
                if (val[0] == '.') val.erase(0, 1);
                cookie.domain = LowerAscii(val);
            } else if (key == "path" && !val.empty()) {
                cookie.path = val;
            } else if (key == "max-age") {
                long long age = std::strtoll(val.c_str(), nullptr, 10);
                if (age <= 0) expired = true;
            } else if (key == "expires") {
                std::string ev = LowerAscii(val);
                if (ev.find("1970") != std::string::npos || ev.find("1969") != std::string::npos) expired = true;
            }
        }
        cookies_.erase(std::remove_if(cookies_.begin(), cookies_.end(),
                                      [&](const HttpCookie& c) {
                                          return c.name == cookie.name && c.domain == cookie.domain &&
                                                 c.path == cookie.path;
                                      }),
                       cookies_.end());
        if (!expired && !cookie.name.empty()) cookies_.push_back(std::move(cookie));
    }
}

HttpResponse HttpClient::Request(const wchar_t* method, const std::string& url, const std::string& body,
                                 const std::vector<std::pair<std::string, std::string>>& headers) {
    HttpResponse resp;
    std::string m;
    for (const wchar_t* p = method; p && *p; ++p) m.push_back(static_cast<char>(*p));
    std::vector<std::pair<std::string, std::string>> sendHeaders = headers;
    bool hasCookie = false;
    for (const auto& h : sendHeaders) {
        if (LowerAscii(h.first) == "cookie") {
            hasCookie = true;
            break;
        }
    }
    if (!hasCookie) {
        std::string cookie = CookieHeaderFor(url);
        if (!cookie.empty()) sendHeaders.emplace_back("Cookie", cookie);
    }
    const std::string proxy = proxy_.empty() ? GetGlobalHttpProxy() : proxy_;
    di::android::HttpResult r = di::android::HttpRequest(m, url, sendHeaders, body, proxy);
    resp.ok = r.ok;
    resp.status = r.status;
    resp.error = std::move(r.error);
    resp.headers = std::move(r.headers);
    resp.body = std::move(r.body);
    if (resp.ok) StoreCookies(url, resp);
    return resp;
}

}  // namespace di::multibot
