#include "gt_login.hpp"
#include "google_browser.hpp"

#include "gt_protocol.hpp"
#include "mini_json.hpp"
#include "obf.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <thread>
#include <unordered_set>
#include <vector>

namespace di::multibot {

std::string NormalizeWorldName(const std::string& input) {
    std::string name = Trim(input);
    for (char& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return name;
}

namespace {

const std::string kMacUA =
    OBF("Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 (KHTML, like Gecko)");
const std::string kDesktopUA =
    OBF("Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0.0.0 "
        "Safari/537.36 Edg/128.0.0.0");
const std::string kUbiUA = OBF("UbiServices_SDK_2022.Release.9_PC64_ansi_static");
const std::string kValKey = OBF("40db4045f2d8c572efe8c4a060605726");
const std::string kLoginOrigin = OBF("https://login.growtopiagame.com");
const std::string kValidateUrl = OBF("https://login.growtopiagame.com/player/growid/login/validate");
const std::string kCheckTokenUrl = OBF(
    "https://login.growtopiagame.com/player/growid/checktoken?valKey=40db4045f2d8c572efe8c4a060605726");
const std::string kLoginHost = OBF("login.growtopiagame.com");
const std::string kSchemeHttps = OBF("https://");
const std::string kSchemeHttp = OBF("http://");
const std::string kServerDataPath = OBF("/growtopia/server_data.php");
const std::string kDashboardPath = OBF("/player/login/dashboard?valKey=");

bool StopRequested(const std::atomic<bool>* stop) {
    return stop && stop->load();
}

std::string StripSchemeHost(std::string host) {
    if (host.rfind(kSchemeHttps, 0) == 0) host.erase(0, 8);
    else if (host.rfind(kSchemeHttp, 0) == 0) host.erase(0, 7);
    std::size_t slash = host.find('/');
    if (slash != std::string::npos) host.erase(slash);
    while (!host.empty() && host.back() == '/') host.pop_back();
    return host;
}

std::string HtmlDecode(std::string s) {
    struct Ent { const char* from; const char* to; };
    static constexpr Ent kEnts[] = {{"&amp;", "&"}, {"&quot;", "\""}, {"&#39;", "'"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&nbsp;", " "}};
    for (const auto& e : kEnts) {
        std::size_t p = 0;
        while ((p = s.find(e.from, p)) != std::string::npos) {
            s.replace(p, std::char_traits<char>::length(e.from), e.to);
            p += std::char_traits<char>::length(e.to);
        }
    }
    return s;
}

std::string StripTags(const std::string& html) {
    std::string out;
    bool inTag = false;
    for (char c : html) {
        if (c == '<') inTag = true;
        else if (c == '>') inTag = false;
        else if (!inTag) out.push_back(c);
    }
    return HtmlDecode(Trim(out));
}

std::string TagAttr(const std::string& tag, const std::string& attr) {
    std::string low = Lower(tag);
    std::string key = Lower(attr);
    std::size_t search = 0;
    while (true) {
        std::size_t p = low.find(key, search);
        if (p == std::string::npos) return {};
        if (p > 0 && !std::isspace(static_cast<unsigned char>(low[p - 1])) && low[p - 1] != '<') {
            search = p + key.size();
            continue;
        }
        std::size_t q = p + key.size();
        while (q < low.size() && std::isspace(static_cast<unsigned char>(low[q]))) ++q;
        if (q >= low.size() || low[q] != '=') {
            search = p + key.size();
            continue;
        }
        ++q;
        while (q < low.size() && std::isspace(static_cast<unsigned char>(low[q]))) ++q;
        if (q >= tag.size()) return {};
        char quote = tag[q];
        if (quote == '"' || quote == '\'') {
            std::size_t end = tag.find(quote, q + 1);
            if (end == std::string::npos) return {};
            return HtmlDecode(tag.substr(q + 1, end - q - 1));
        }
        std::size_t end = q;
        while (end < tag.size() && !std::isspace(static_cast<unsigned char>(tag[end])) && tag[end] != '>') ++end;
        return HtmlDecode(tag.substr(q, end - q));
    }
}

std::string NormalizeHref(const std::string& hrefIn, const std::string& loginHost) {
    std::string href = Trim(hrefIn);
    if (href.empty()) return {};
    if (href.rfind(kSchemeHttps, 0) == 0 || href.rfind(kSchemeHttp, 0) == 0) return href;
    if (href.rfind("//", 0) == 0) return "https:" + href;
    if (href.front() == '/') return kSchemeHttps + loginHost + href;
    return kSchemeHttps + loginHost + "/" + href;
}

std::string ExtractHtmlRedirect(const std::string& html, const std::string& loginHost) {
    std::string low = Lower(html);
    std::size_t pos = 0;
    while (true) {
        std::size_t m = low.find("<meta", pos);
        if (m == std::string::npos) break;
        std::size_t end = html.find('>', m);
        if (end == std::string::npos) break;
        std::string tag = html.substr(m, end - m + 1);
        if (Lower(TagAttr(tag, "http-equiv")).find("refresh") != std::string::npos) {
            std::string content = TagAttr(tag, "content");
            std::string clow = Lower(content);
            std::size_t u = clow.find("url=");
            if (u != std::string::npos) {
                std::string rest = Trim(content.substr(u + 4));
                if (!rest.empty() && (rest.front() == '\'' || rest.front() == '"')) rest.erase(rest.begin());
                if (!rest.empty() && (rest.back() == '\'' || rest.back() == '"')) rest.pop_back();
                rest = Trim(rest);
                if (!rest.empty()) return NormalizeHref(rest, loginHost);
            }
        }
        pos = end + 1;
    }
    pos = 0;
    while (true) {
        std::size_t a = low.find("<a", pos);
        if (a == std::string::npos) return {};
        std::size_t end = html.find('>', a);
        if (end == std::string::npos) return {};
        std::string tag = html.substr(a, end - a + 1);
        std::string href = TagAttr(tag, "href");
        if (href.find("/steam/redirect") != std::string::npos ||
            href.find(OBF("/player/login/dashboard")) != std::string::npos) {
            return NormalizeHref(href, loginHost);
        }
        pos = end + 1;
    }
}

std::string PipeBody(const std::vector<std::pair<std::string, std::string>>& fields) {
    std::string out;
    for (const auto& kv : fields) {
        out += kv.first + "|" + kv.second + "\n";
    }
    return out;
}

std::optional<std::string> JsonStringField(const std::string& body, const std::string& key) {
    std::string needle = "\"" + key + "\"";
    std::size_t p = body.find(needle);
    if (p == std::string::npos) return std::nullopt;
    p += needle.size();
    while (p < body.size() && std::isspace(static_cast<unsigned char>(body[p]))) ++p;
    if (p >= body.size() || body[p] != ':') return std::nullopt;
    ++p;
    while (p < body.size() && std::isspace(static_cast<unsigned char>(body[p]))) ++p;
    if (p >= body.size() || body[p] != '"') return std::nullopt;
    ++p;
    std::string out;
    while (p < body.size()) {
        char c = body[p++];
        if (c == '"') return out;
        if (c != '\\') {
            out.push_back(c);
            continue;
        }
        if (p >= body.size()) break;
        char e = body[p++];
        switch (e) {
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                if (p + 4 <= body.size()) {
                    unsigned code = static_cast<unsigned>(std::strtoul(body.substr(p, 4).c_str(), nullptr, 16));
                    p += 4;
                    if (code >= 0x20 && code <= 0x7E) out.push_back(static_cast<char>(code));
                    else out.push_back('?');
                }
                break;
            }
            default: out.push_back(e); break;
        }
    }
    return std::nullopt;
}

std::string ExtractDanger(const std::string& body) {
    std::string low = Lower(body);
    std::size_t p = low.find("text-danger");
    while (p != std::string::npos) {
        std::size_t gt = body.find('>', p);
        if (gt == std::string::npos) break;
        std::size_t end = body.find("</", gt);
        if (end == std::string::npos) break;
        std::string text = StripTags(body.substr(gt + 1, end - gt - 1));
        if (!text.empty()) return text;
        p = low.find("text-danger", end);
    }
    if (auto msg = JsonStringField(body, "message")) return *msg;
    if (auto err = JsonStringField(body, "error")) return *err;
    return {};
}

std::string ShortBody(const std::string& body) {
    std::string s = StripTags(body);
    std::string clean;
    for (char c : s) {
        if (c == '\r' || c == '\n' || c == '\t') clean.push_back(' ');
        else clean.push_back(c);
    }
    clean = Trim(clean);
    if (clean.size() > 180) clean.resize(180);
    return clean;
}

bool IsHex32(const std::string& v) {
    if (v.size() != 32) return false;
    return std::all_of(v.begin(), v.end(), [](unsigned char c) { return std::isxdigit(c) != 0; });
}

bool IsPlatformField(const std::string& v) {
    if (v.empty()) return false;
    for (unsigned char c : v) {
        if (!std::isdigit(c) && c != ',') return false;
    }
    return true;
}

bool IsHashField(const std::string& v) {
    if (v.empty()) return false;
    std::size_t i = v[0] == '-' ? 1 : 0;
    if (i >= v.size()) return false;
    for (; i < v.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(v[i]))) return false;
    }
    return true;
}

bool IsMac(const std::string& m) {
    int octets = 0;
    std::size_t i = 0;
    while (i < m.size()) {
        if (i + 1 >= m.size() || !std::isxdigit(static_cast<unsigned char>(m[i])) ||
            !std::isxdigit(static_cast<unsigned char>(m[i + 1]))) {
            return false;
        }
        ++octets;
        i += 2;
        if (i < m.size()) {
            if (m[i] != ':' || i + 1 >= m.size()) return false;
            ++i;
        }
    }
    return octets == 6;
}

std::string BuildGoogleDashboardBody(const std::string& meta, std::string& rid, std::string& wk,
                                     std::string& mac) {
    const std::string kGoogleKLV = OBF("d5b6a4db4c447f27ea82d5b1f88bee159346933659f635be5fe0b028c53408af");
    rid = "D50B04D059FE95BAAE390570F7866AD4";
    wk = RandomHex(32);
    mac = RandomMac();
    std::vector<std::string> lines = {
        "tankIDName|",
        "tankIDPass|",
        "requestedName|" + RandomDigits(5),
        "f|1",
        "protocol|" + std::to_string(kProtocol),
        "game_version|" + std::string(kGameVersion),
        "fz|22745624",
        "lmode|0",
        "cbits|1024",
        "player_age|22",
        "GDPR|2",
        "category|_-5000",
        "totalPlaytime|0",
        "klv|" + std::string(kGoogleKLV),
        "hash2|-" + RandomDigits(9),
        "meta|" + UrlEncode(meta),
        "fhash|" + std::to_string(kFHash),
        "rid|" + rid,
        "platformID|0,1,1",
        "deviceVersion|0",
        "country|id",
        "hash|-" + RandomDigits(10),
        "mac|" + mac,
        "wk|" + wk,
        "zf|283949556",
    };
    std::string body;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (i > 0) body += "%0A";
        body += lines[i];
    }
    return body;
}

std::string FindGoogleRedirectLink(const std::string& html, const std::string& host) {
    std::string low = Lower(html);
    std::size_t pos = 0;
    while (true) {
        std::size_t a = low.find("<a", pos);
        if (a == std::string::npos) break;
        std::size_t end = html.find('>', a);
        if (end == std::string::npos) break;
        std::string tag = html.substr(a, end - a + 1);
        std::string href = TagAttr(tag, "href");
        if (Lower(href).find("/google/redirect") != std::string::npos) return NormalizeHref(href, host);
        pos = end + 1;
    }
    return {};
}

std::string NormalizeKey(std::string key) {
    key = Lower(Trim(key));
    key.erase(std::remove_if(key.begin(), key.end(), [](unsigned char c) { return c == '_' || c == '-'; }), key.end());
    return key;
}

}  // namespace

std::string ProviderProtocol() {
    if (const char* p = std::getenv("DEEPINTERNAL_PROVIDER_PROTOCOL")) {
        std::string v = Trim(p);
        if (!v.empty()) return v;
    }
    return "225";
}

std::string DefaultKlv(const std::string& rid, const std::string& hash) {
    int hv = 0;
    try {
        hv = std::stoi(hash);
    } catch (...) {
        hv = 0;
    }
    return ComputeKlv(kGameVersion, std::to_string(kProtocol), rid, hv);
}

bool FetchServerData(HttpClient& client, ServerData& out, std::string& err, const std::atomic<bool>* stop) {
    static constexpr const char* kHosts[] = {"www.growtopia1.com", "www.growtopia2.com"};
    std::string body = "platform=0&protocol=" + std::to_string(kProtocol) + "&version=" + std::string(kGameVersion);
    std::vector<std::pair<std::string, std::string>> headers = {
        {"User-Agent", kUbiUA}, {"Content-Type", "application/x-www-form-urlencoded"}};
    std::string lastError;
    for (const char* host : kHosts) {
        if (StopRequested(stop)) {
            err = "stopped";
            return false;
        }
        std::string url = kSchemeHttps + host + kServerDataPath;
        HttpResponse resp = client.Post(url, body, headers);
        if (!resp.ok) {
            lastError = resp.error;
            continue;
        }
        if (resp.status < 200 || resp.status >= 300) {
            lastError = "HTTP " + std::to_string(resp.status);
            continue;
        }
        ServerData d;
        d.raw = resp.body;
        std::size_t pos = 0;
        while (pos < resp.body.size()) {
            std::size_t end = resp.body.find('\n', pos);
            if (end == std::string::npos) end = resp.body.size();
            std::string line = Trim(resp.body.substr(pos, end - pos));
            pos = end + 1;
            std::size_t bar = line.find('|');
            if (bar == std::string::npos) continue;
            std::string key = Lower(Trim(line.substr(0, bar)));
            std::string value = Trim(line.substr(bar + 1));
            if (key == "server") d.server = value;
            else if (key == "port") d.port = value;
            else if (key == "loginurl") d.loginUrl = value;
            else if (key == "meta") d.meta = value;
            else if (key == "type") d.serverType = std::atoi(value.c_str());
        }
        if (d.Valid()) {
            out = std::move(d);
            err.clear();
            return true;
        }
        lastError = "missing required server_data fields";
    }
    err = lastError.empty() ? "server_data fetch failed" : lastError;
    return false;
}

std::optional<ParsedToken> ParseTokenInput(const std::string& input, std::string& err) {
    std::string t = Trim(input);
    if (t.empty()) {
        err = "token input is empty";
        return std::nullopt;
    }
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (true) {
        std::size_t bar = t.find('|', start);
        if (bar == std::string::npos) {
            parts.push_back(Trim(t.substr(start)));
            break;
        }
        parts.push_back(Trim(t.substr(start, bar - start)));
        start = bar + 1;
    }

    if (parts.size() == 2) {
        const std::string& sisa = parts[1];
        std::size_t c1 = sisa.rfind(':');
        std::size_t c2 = (c1 == std::string::npos || c1 == 0) ? std::string::npos : sisa.rfind(':', c1 - 1);
        std::size_t c3 = (c2 == std::string::npos || c2 == 0) ? std::string::npos : sisa.rfind(':', c2 - 1);
        if (c3 != std::string::npos) {
            std::string mac = sisa.substr(0, c3);
            std::string rid = sisa.substr(c3 + 1, c2 - c3 - 1);
            std::string wk = sisa.substr(c2 + 1, c1 - c2 - 1);
            std::string ltoken = sisa.substr(c1 + 1);
            if (!ltoken.empty() && IsHex32(rid) && IsHex32(wk) && IsMac(mac)) {
                parts = {ltoken, rid, mac, wk};
            }
        }
    }

    if (parts.size() == 3 && !parts[0].empty() && parts[0].find('@') != std::string::npos &&
        IsPlatformField(parts[2])) {
        const std::string& mid = parts[1];
        std::vector<std::size_t> colons;
        for (std::size_t p = mid.find(':'); p != std::string::npos; p = mid.find(':', p + 1)) {
            colons.push_back(p);
            if (colons.size() >= 9) break;
        }
        if (colons.size() >= 9) {
            std::string mac = mid.substr(0, colons[5]);
            std::string rid = mid.substr(colons[5] + 1, colons[6] - colons[5] - 1);
            std::string wk = mid.substr(colons[6] + 1, colons[7] - colons[6] - 1);
            std::string hash = mid.substr(colons[7] + 1, colons[8] - colons[7] - 1);
            std::string ltoken = mid.substr(colons[8] + 1);
            if (IsMac(mac) && IsHex32(rid) && (IsHex32(wk) || Lower(wk) == "none0") && IsHashField(hash) &&
                !ltoken.empty()) {
                ParsedToken rec;
                rec.localId = parts[0];
                rec.name = parts[0];
                rec.mac = mac;
                rec.rid = rid;
                rec.wk = wk;
                rec.hash = hash;
                rec.token = ltoken;
                rec.platformId = parts[2];
                rec.googleRefresh = false;
                rec.directLtoken = true;
                return rec;
            }
        }
    }

    if (parts.size() == 7 && !parts[0].empty() && IsMac(parts[1]) && IsHex32(parts[2]) &&
        (IsHex32(parts[3]) || Lower(parts[3]) == "none0") && IsHashField(parts[4]) && !parts[5].empty() &&
        IsPlatformField(parts[6])) {
        ParsedToken rec;
        rec.localId = parts[0];
        rec.name = parts[0];
        rec.mac = parts[1];
        rec.rid = parts[2];
        rec.wk = parts[3];
        rec.hash = parts[4];
        rec.token = parts[5];
        rec.platformId = parts[6];
        rec.googleRefresh = false;
        rec.directLtoken = true;
        return rec;
    }

    if (parts.size() == 5 && !parts[0].empty() && IsMac(parts[1]) && IsHex32(parts[2]) &&
        IsPlatformField(parts[3]) && !parts[4].empty()) {
        ParsedToken rec;
        rec.localId = parts[0];
        rec.name = parts[0];
        rec.mac = parts[1];
        rec.rid = parts[2];
        rec.platformId = parts[3];
        rec.token = parts[4];
        rec.wk = kDefaultWk;
        rec.googleRefresh = false;
        rec.directLtoken = true;
        return rec;
    }

    bool keyed = false;
    for (const auto& part : parts) {
        std::size_t colon = part.find(':');
        if (colon == std::string::npos) continue;
        std::string key = NormalizeKey(part.substr(0, colon));
        if (key == "token" || key == "refreshtoken" || key == "rid" || key == "mac" || key == "wk" ||
            key == "platform" || key == "platformid" || key == "name" || key == "username" || key == "cbits" ||
            key == "playerage" || key == "vid") {
            keyed = true;
            break;
        }
    }

    ParsedToken rec;
    if (!keyed && parts.size() == 1) {
        rec.token = parts[0];
        rec.rid = kDefaultRid;
        rec.mac = kDefaultMac;
        rec.wk = kDefaultWk;
        rec.googleRefresh = true;
    } else if (!keyed) {
        if (parts.size() != 4) {
            err = "expected refreshToken|rid|mac|wk, ID|MAC|RID|PLATFORM|LTOKEN, or keyed token:/mac:/wk:/rid: record";
            return std::nullopt;
        }
        rec.token = parts[0];
        rec.rid = parts[1];
        rec.mac = parts[2];
        rec.wk = parts[3];
    } else {
        std::unordered_set<std::string> seen;
        for (const auto& part : parts) {
            std::size_t colon = part.find(':');
            if (colon == std::string::npos) continue;
            std::string key = NormalizeKey(part.substr(0, colon));
            std::string value = Trim(part.substr(colon + 1));
            bool refreshKey = key == "refreshtoken";
            if (refreshKey) key = "token";
            if (key == "platformid") key = "platform";
            if (key == "username") key = "name";
            bool known = key == "token" || key == "rid" || key == "mac" || key == "wk" || key == "platform" ||
                         key == "name" || key == "cbits" || key == "playerage" || key == "vid";
            if (!known) continue;
            if (!seen.insert(key).second) {
                err = "duplicate key in token record: " + key;
                return std::nullopt;
            }
            if (key == "token") {
                rec.token = value;
                rec.googleRefresh = !refreshKey ? false : true;
                if (refreshKey) rec.googleRefresh = true;
            } else if (key == "rid") rec.rid = value;
            else if (key == "mac") rec.mac = value;
            else if (key == "wk") rec.wk = value;
            else if (key == "platform") rec.platformId = value;
            else if (key == "name") rec.name = value;
            else if (key == "cbits") rec.cbits = value;
            else if (key == "playerage") rec.playerAge = value;
            else if (key == "vid") rec.vid = value;
        }
        if (rec.token.empty() && !rec.googleRefresh) rec.googleRefresh = true;
    }

    std::string lowWk = Lower(rec.wk);
    if (rec.token.empty()) {
        err = "token field is empty";
        return std::nullopt;
    }
    if (rec.rid.size() != 32 || rec.mac.empty() || !(rec.wk.size() == 32 || lowWk == "none0")) {
        err = "invalid device record (need rid 32 hex, mac, wk 32 hex or NONE0)";
        return std::nullopt;
    }
    return rec;
}

LoginIdentity MakeDefaultIdentity() {
    LoginIdentity id;
    id.gameVersion = kGameVersion;
    id.rid = kDefaultRid;
    id.mac = kDefaultMac;
    id.wk = kDefaultWk;
    id.hash = kDefaultHash;
    id.hash2 = kDefaultHash2;
    id.fz = kDefaultFz;
    id.zf = kDefaultZf;
    id.cbits = "1536";
    id.playerAge = "23";
    id.gdpr = "2";
    id.country = kDefaultCountry;
    id.category = "_16";
    id.totalPlaytime = "0";
    id.platformId = kDefaultPlatformId;
    id.klv = DefaultKlv(id.rid, id.hash);
    return id;
}

LoginIdentity MakeGoogleIdentity(const ParsedToken& token, bool provider) {
    LoginIdentity id;
    id.gameVersion = kGameVersion;
    id.rid = token.rid;
    id.mac = token.mac;
    id.wk = token.wk;
    id.hash = token.hash.empty() ? std::to_string(HashString(id.mac + "RT")) : token.hash;
    id.category = "_-5100";
    id.totalPlaytime = "0";
    id.fz = "22243512";
    id.zf = "31631978";
    id.steamToken.clear();
    if (provider) {
        id.vid = token.vid;
        id.tankIdName = token.name;
        id.cbits = "1024";
        id.playerAge = token.playerAge.empty() ? "25" : token.playerAge;
        id.gdpr = "1";
        id.country = "us";
        id.platformId = token.platformId.empty() ? "1" : token.platformId;
        id.hash2 = std::to_string(HashString(RandomHex(16) + "RT"));
        id.klv = ComputeKlv(kGameVersion, ProviderProtocol(), id.rid, HashString(id.hash));
    } else {
        id.hash2 = std::to_string(HashString(RandomHex(16) + "RT"));
        id.cbits = "1024";
        id.playerAge = "20";
        id.gdpr = "2";
        id.country = "jp";
        id.platformId = "0,1,1";
        id.klv = ComputeKlv(kGameVersion, std::to_string(kProtocol), id.rid, HashString(id.hash));
        if (token.directLtoken) {
            if (!token.platformId.empty()) id.platformId = token.platformId;
            if (!token.localId.empty()) id.tankIdName = token.localId;
        }
    }
    return id;
}

std::string BuildChecktokenClientData(const LoginIdentity& id, const std::string& meta, bool oauth) {
    const std::string fhash = std::to_string(kFHash);
    if (oauth) {
        std::string s;
        std::string vidLine = id.vid.empty() ? std::string() : ("vid|" + id.vid + "\n");
        s = "tankIDName|" + id.tankIdName + "\ntankIDPass|\nrequestedName|\nf|1\nprotocol|" +
            ProviderProtocol() + "\ngame_version|" + id.gameVersion + "\ncbits|" + id.cbits +
            "\nplayer_age|" + id.playerAge + "\nGDPR|" + id.gdpr + "\nFCMToken|\ncategory|" + id.category +
            "\ntotalPlaytime|" + id.totalPlaytime + "\nklv|" + id.klv + "\nhash2|" + id.hash2 + "\n" + vidLine +
            "aid|\nmeta|" + meta + "\nfhash|" + fhash + "\nrid|" + id.rid + "\nplatformID|" + id.platformId +
            "\ndeviceVersion|0\ncountry|" + id.country + "\nhash|" + id.hash + "\nmac|" + id.mac + "\nwk|" +
            id.wk + "\n";
        return s;
    }
    return "tankIDName|\ntankIDPass|\nrequestedName|\nf|1\nprotocol|" + std::string(std::to_string(kProtocol)) +
           "\ngame_version|" + id.gameVersion + "\nfz|" + id.fz + "\ncbits|" + id.cbits + "\nplayer_age|" +
           id.playerAge + "\nGDPR|" + id.gdpr + "\nFCMToken|\ncategory|" + id.category +
           "\ntotalPlaytime|" + id.totalPlaytime + "\nklv|" + id.klv + "\nhash2|" + id.hash2 + "\nvid|" +
           id.vid + "\naid|\nmeta|" + meta + "\nfhash|" + fhash + "\nrid|" + id.rid + "\nplatformID|" +
           id.platformId + "\ndeviceVersion|0\ncountry|" + id.country + "\nhash|" + id.hash + "\nmac|" +
           id.mac + "\nwk|" + id.wk + "\nzf|" + id.zf + "\nlmode|1\n";
}

bool GoogleCheckToken(HttpClient& client, const std::string& refreshToken, const std::string& clientData,
                      std::string& outLtoken, std::string& err, const std::atomic<bool>* stop) {
    if (StopRequested(stop)) {
        err = "stopped";
        return false;
    }
    if (Trim(refreshToken).empty()) {
        err = "refresh token is empty";
        return false;
    }
    std::string body = "refreshToken=" + UrlEncode(Trim(refreshToken)) + "&clientData=" + UrlEncode(clientData);
    std::vector<std::pair<std::string, std::string>> headers = {
        {"User-Agent", kUbiUA}, {"Content-Type", "application/x-www-form-urlencoded"}};
    HttpResponse resp = client.Post(kCheckTokenUrl, body, headers);
    for (int hop = 0; hop < 6 && resp.ok; ++hop) {
        if (resp.status != 301 && resp.status != 302 && resp.status != 303 && resp.status != 307 &&
            resp.status != 308) {
            break;
        }
        std::string location = Trim(resp.Header("Location"));
        if (location.empty()) break;
        if (location.rfind("//", 0) == 0) location = "https:" + location;
        else if (location[0] == '/') location = std::string(kLoginOrigin) + location;
        else if (location.rfind(kSchemeHttp, 0) != 0 && location.rfind(kSchemeHttps, 0) != 0) {
            location = std::string(kLoginOrigin) + "/" + location;
        }
        if (resp.status == 307 || resp.status == 308) {
            resp = client.Post(location, body, headers);
        } else {
            resp = client.Get(location, {{"User-Agent", kUbiUA}});
        }
    }
    if (StopRequested(stop)) {
        err = "stopped";
        return false;
    }
    for (int hop = 0; hop < 4 && resp.ok && resp.status >= 200 && resp.status < 300; ++hop) {
        std::string trimmed = Trim(resp.body);
        if (trimmed.empty() || trimmed[0] == '{') break;
        std::string next = ExtractHtmlRedirect(resp.body, kLoginHost);
        if (next.empty()) break;
        resp = client.Get(next, {{"User-Agent", kUbiUA}});
    }
    if (StopRequested(stop)) {
        err = "stopped";
        return false;
    }
    if (!resp.ok) {
        err = "checktoken transport failed: " + resp.error;
        return false;
    }
    if (resp.status < 200 || resp.status >= 300) {
        std::string detail = ExtractDanger(resp.body);
        if (detail.empty()) detail = ShortBody(resp.body);
        err = "checktoken HTTP " + std::to_string(resp.status) + (detail.empty() ? "" : " - " + detail);
        return false;
    }
    std::string status = JsonStringField(resp.body, "status").value_or(std::string());
    if (status != "success") {
        if (status.empty()) {
            std::string detail = ExtractDanger(resp.body);
            if (detail.empty()) detail = ShortBody(resp.body);
            err = "checktoken returned non-JSON/rejected response" + (detail.empty() ? "" : ": " + detail);
            return false;
        }
        std::string message = JsonStringField(resp.body, "message").value_or(std::string());
        if (message.empty()) message = JsonStringField(resp.body, "error").value_or(status);
        err = "checktoken failed: " + message;
        return false;
    }
    auto token = JsonStringField(resp.body, "token");
    if (!token || Trim(*token).empty()) {
        err = "checktoken succeeded but response token missing";
        return false;
    }
    outLtoken = Trim(*token);
    return true;
}

bool DashboardLinks(HttpClient& client, const ServerData& server, std::string& growUrl, std::string& googleUrl,
                    std::string& err, const std::atomic<bool>* stop) {
    if (StopRequested(stop)) {
        err = "stopped";
        return false;
    }
    std::string host = StripSchemeHost(server.loginUrl);
    if (host.empty()) host = kLoginHost;
    LoginIdentity id = MakeDefaultIdentity();
    std::string klv = DefaultKlv(id.rid, id.hash);
    std::vector<std::pair<std::string, std::string>> fields = {
        {"tankIDName", ""}, {"tankIDPass", ""}, {"player_age", "25"}, {"totalPlaytime", "0"},
        {"fhash", std::to_string(kFHash)}, {"country", "us"}, {"requestedName", ""}, {"f", "1"},
        {"GDPR", "1"}, {"klv", klv}, {"rid", id.rid}, {"hash", id.hash},
        {"protocol", std::to_string(kProtocol)}, {"game_version", id.gameVersion}, {"FCMToken", ""},
        {"hash2", id.hash2}, {"platformID", "0,1,1"}, {"mac", id.mac}, {"fz", "31631978"},
        {"cbits", "0"}, {"category", "_-5100"}, {"meta", server.meta}, {"deviceVersion", "0"}, {"wk", id.wk}};
    std::string url = kSchemeHttps + host + kDashboardPath + kValKey;
    std::string body = PipeBody(fields);
    std::vector<std::pair<std::string, std::string>> headers = {
        {"User-Agent", kMacUA}, {"Content-Type", "application/x-www-form-urlencoded"}};
    std::string html;
    bool first = true;
    for (int hop = 0; hop < 7; ++hop) {
        if (StopRequested(stop)) {
            err = "stopped";
            return false;
        }
        HttpResponse resp = first ? client.Post(url, body, headers) : client.Get(url, headers);
        first = false;
        if (!resp.ok) {
            err = "dashboard request failed: " + resp.error;
            return false;
        }
        if (resp.status == 301 || resp.status == 302 || resp.status == 303 || resp.status == 307 || resp.status == 308) {
            std::string loc = resp.Header("Location");
            if (loc.empty()) {
                err = "dashboard redirect without Location";
                return false;
            }
            url = NormalizeHref(loc, host);
            continue;
        }
        if (resp.status < 200 || resp.status >= 300) {
            std::string detail = ExtractDanger(resp.body);
            if (detail.empty()) detail = ShortBody(resp.body);
            err = "dashboard HTTP " + std::to_string(resp.status) + (detail.empty() ? "" : " - " + detail);
            return false;
        }
        std::string next = ExtractHtmlRedirect(resp.body, host);
        if (!next.empty() && hop < 6) {
            url = next;
            continue;
        }
        html = resp.body;
        break;
    }
    if (html.empty()) {
        err = "dashboard redirect limit reached";
        return false;
    }
    std::string low = Lower(html);
    std::size_t pos = 0;
    while (true) {
        std::size_t a = low.find("<a", pos);
        if (a == std::string::npos) break;
        std::size_t end = html.find('>', a);
        if (end == std::string::npos) break;
        std::string tag = html.substr(a, end - a + 1);
        std::string href = TagAttr(tag, "href");
        std::string onclick = Lower(TagAttr(tag, "onclick"));
        if (!href.empty()) {
            std::string norm = NormalizeHref(href, host);
            if (onclick.find("optionchose('apple')") != std::string::npos) {
            } else if (onclick.find("optionchose('google')") != std::string::npos) {
                googleUrl = norm;
            } else if (onclick.find("optionchose('grow')") != std::string::npos) {
                growUrl = norm;
            } else if (href.find("/google/redirect") != std::string::npos && googleUrl.empty()) {
                googleUrl = norm;
            } else if (norm.find("/player/growid/login?") != std::string::npos && growUrl.empty()) {
                growUrl = norm;
            } else if (href.find("/growid/login") != std::string::npos &&
                       href.find("/validate") == std::string::npos && growUrl.empty()) {
                growUrl = norm;
            }
        }
        pos = end + 1;
    }
    return true;
}

bool GrowIdLogin(HttpClient& client, const std::string& username, const std::string& password,
                 const ServerData& server, std::string& outToken, std::string& err,
                 const std::atomic<bool>* stop) {
    if (username.empty() || password.empty()) {
        err = "GrowID username/password is empty";
        return false;
    }
    if (StopRequested(stop)) {
        err = "stopped";
        return false;
    }
    std::string growUrl, googleUrl;
    if (!DashboardLinks(client, server, growUrl, googleUrl, err, stop)) return false;
    if (growUrl.empty()) {
        err = "GrowID login link not found on dashboard";
        return false;
    }
    std::vector<std::pair<std::string, std::string>> headers = {{"User-Agent", kMacUA}};
    HttpResponse page = client.Get(growUrl, headers);
    if (!page.ok) {
        err = "GrowID login page failed: " + page.error;
        return false;
    }
    if (page.status < 200 || page.status >= 300) {
        err = "GrowID login page HTTP " + std::to_string(page.status);
        return false;
    }
    std::string low = Lower(page.body);
    std::string csrf;
    std::size_t pos = 0;
    while (true) {
        std::size_t in = low.find("<input", pos);
        if (in == std::string::npos) break;
        std::size_t end = page.body.find('>', in);
        if (end == std::string::npos) break;
        std::string tag = page.body.substr(in, end - in + 1);
        std::string tlow = Lower(tag);
        if (tlow.find("name=\"_token\"") != std::string::npos || tlow.find("name='_token'") != std::string::npos) {
            csrf = TagAttr(tag, "value");
            if (!csrf.empty()) break;
        }
        pos = end + 1;
    }
    if (csrf.empty()) {
        err = "failed to extract CSRF token from GrowID login page";
        return false;
    }
    if (StopRequested(stop)) {
        err = "stopped";
        return false;
    }
    std::string body = "_token=" + UrlEncode(csrf) + "&growId=" + UrlEncode(username) + "&password=" + UrlEncode(password);
    std::vector<std::pair<std::string, std::string>> postHeaders = {
        {"User-Agent", kMacUA}, {"Content-Type", "application/x-www-form-urlencoded"},
        {"Origin", kLoginOrigin}, {"Referer", growUrl}};
    HttpResponse resp = client.Post(kValidateUrl, body, postHeaders);
    if (!resp.ok) {
        err = "GrowID validate transport failed: " + resp.error;
        return false;
    }
    if (resp.status != 200) {
        std::string detail = ExtractDanger(resp.body);
        if (detail.empty()) detail = ShortBody(resp.body);
        err = "GrowID login HTTP " + std::to_string(resp.status) + (detail.empty() ? "" : " - " + detail);
        return false;
    }
    auto token = JsonStringField(resp.body, "token");
    if (!token || Trim(*token).empty()) {
        std::string detail = ExtractDanger(resp.body);
        if (detail.empty()) detail = ShortBody(resp.body);
        err = "GrowID login failed" + (detail.empty() ? ": missing token field" : ": " + detail);
        return false;
    }
    outToken = Trim(*token);
    return true;
}

bool LoginAndFetchToken(HttpClient& client, const LoginInput& input, LoginResult& out, const LogFn& log,
                        const std::atomic<bool>* stop) {
    out = LoginResult{};
    out.mode = input.mode;
    ServerData server;
    std::string err;
    if (log) log("fetching server_data...");
    if (!FetchServerData(client, server, err, stop)) {
        out.error = err;
        return false;
    }
    out.server = server;
    if (input.mode == LoginMode::GrowId) {
        if (log) log("GrowID dashboard login as " + input.username + "...");
        std::string token;
        if (!GrowIdLogin(client, Trim(input.username), input.password, server, token, err, stop)) {
            out.error = err;
            return false;
        }
        out.identity = MakeDefaultIdentity();
        out.sessionToken = token;
        out.provider = false;
        out.oauthFlow = false;
        out.ok = true;
        if (log) log("GrowID login token acquired");
        return true;
    }
    auto parsedOpt = ParseTokenInput(input.token, err);
    if (!parsedOpt) {
        out.error = err;
        return false;
    }
    const ParsedToken& parsed = *parsedOpt;
    if (parsed.directLtoken) {
        out.provider = true;
        out.oauthFlow = true;
        out.directLtoken = true;
        out.identity = MakeGoogleIdentity(parsed, true);
        bool exchangedOk = false;
        std::string exErr;
        if (input.bypassLtokenCheck) {
            out.sessionToken = parsed.token;
            if (log) log("bypass_logon enabled, using provided ltoken directly");
        } else {
            LoginIdentity ctId = out.identity;
            std::string exchanged;
            if (log) log("exchanging custom token via checktoken...");
            std::string clientData = BuildChecktokenClientData(ctId, server.meta, true);
            exchangedOk = GoogleCheckToken(client, parsed.token, clientData, exchanged, exErr, stop);
            if (!exchangedOk && !ctId.platformId.empty() && ctId.platformId != "0") {
                ctId.platformId = "0";
                clientData = BuildChecktokenClientData(ctId, server.meta, true);
                exchanged.clear();
                exErr.clear();
                exchangedOk = GoogleCheckToken(client, parsed.token, clientData, exchanged, exErr, stop);
            }
            if (exchangedOk) {
                out.sessionToken = exchanged;
                if (log) log("custom token exchanged via checktoken");
            } else {
                out.sessionToken = parsed.token;
                if (log) log("custom checktoken failed (" + exErr + "), using provided ltoken directly");
            }
        }
        out.ok = true;
        if (log) log("direct ltoken login acquired" + std::string(parsed.localId.empty() ? "" : (" as " + parsed.localId)));
        return true;
    }
    out.provider = !parsed.googleRefresh;
    out.oauthFlow = true;
    out.identity = MakeGoogleIdentity(parsed, out.provider);
    if (log) log(std::string("authenticating via checktoken (") + (out.provider ? "provider token" : "Google refresh token") + ")...");
    std::string clientData = BuildChecktokenClientData(out.identity, server.meta, out.provider);
    if (!GoogleCheckToken(client, parsed.token, clientData, out.sessionToken, err, stop)) {
        out.error = err;
        return false;
    }
    out.ok = true;
    if (log) log("checktoken session acquired");
    return true;
}

std::string BuildProviderIdentityBody(const LoginIdentity& id, const std::string& protocol,
                                      const std::string& meta) {
    std::string s;
    s += "tankIDName|\ntankIDPass|\nrequestedName|\nf|1\n";
    s += "protocol|" + protocol + "\n";
    s += "game_version|" + id.gameVersion + "\n";
    s += "cbits|" + id.cbits + "\n";
    s += "player_age|" + id.playerAge + "\n";
    s += "GDPR|" + id.gdpr + "\n";
    s += "FCMToken|\n";
    s += "category|" + id.category + "\n";
    s += "totalPlaytime|" + id.totalPlaytime + "\n";
    s += "klv|" + id.klv + "\n";
    s += "hash2|" + id.hash2 + "\n";
    s += "vid|" + id.vid + "\n";
    s += "aid|\n";
    s += "meta|" + meta + "\n";
    s += "fhash|" + std::to_string(kFHash) + "\n";
    s += "rid|" + id.rid + "\n";
    s += "platformID|" + id.platformId + "\n";
    s += "deviceVersion|0\n";
    s += "country|" + id.country + "\n";
    s += "hash|" + id.hash + "\n";
    s += "mac|" + id.mac + "\n";
    s += "wk|" + id.wk + "\n";
    return s;
}

std::string BuildGatewayPacket(const LoginResult& login) {
    const LoginIdentity& id = login.identity;
    if (login.mode == LoginMode::Google) {
        if (login.directLtoken) {
            return "protocol|" + ProviderProtocol() + "\nltoken|" + login.sessionToken + "\nplatformID|2\n";
        }
        if (login.provider) {
            std::string s = BuildProviderIdentityBody(id, ProviderProtocol(), login.server.meta);
            s += "lmode|1\n";
            s += "ltoken|" + login.sessionToken + "\n";
            return s;
        }
        if (login.directLtoken && !id.platformId.empty()) {
            return "protocol|" + ProviderProtocol() + "\nltoken|" + login.sessionToken +
                   "\nplatformID|" + id.platformId + "\n";
        }
        return "protocol|" + std::to_string(kProtocol) + "\nltoken|" + login.sessionToken +
               "\nplatformID|2\n";
    }
    int dots = 0;
    for (char c : login.sessionToken) {
        if (c == '.') ++dots;
    }
    if (dots >= 2) {
        std::string s;
        s += "UbiTicket|" + login.sessionToken + "\nrequestedName|\nf|1\nprotocol|" +
             std::to_string(kProtocol) + "\n";
        s += "game_version|" + id.gameVersion + "\nfz|" + id.fz + "\ncbits|" + id.cbits + "\nplayer_age|" +
             id.playerAge + "\nGDPR|" + id.gdpr + "\nFCMToken|\n";
        s += "category|" + id.category + "\ntotalPlaytime|" + id.totalPlaytime + "\nklv|" + id.klv +
             "\nsteamToken|" + id.steamToken + "\nhash2|" + id.hash2 + "\nmeta|" + login.server.meta +
             "\nfhash|" + std::to_string(kFHash) + "\n";
        s += "rid|" + id.rid + "\nplatformID|" + id.platformId + "\ndeviceVersion|0\ncountry|" + id.country +
             "\nhash|" + id.hash + "\nmac|" + id.mac + "\nwk|" + id.wk + "\nzf|" + id.zf + "\n";
        return s;
    }
    std::string s;
    s += "protocol|" + std::to_string(kProtocol) + "\nltoken|" + login.sessionToken + "\nplatformID|" +
         id.platformId + "\nrequestedName|\nf|1\n";
    s += "game_version|" + id.gameVersion + "\nfz|" + id.fz + "\ncbits|" + id.cbits + "\nplayer_age|" +
         id.playerAge + "\nGDPR|" + id.gdpr + "\nFCMToken|\n";
    s += "category|" + id.category + "\ntotalPlaytime|" + id.totalPlaytime + "\nklv|" + id.klv +
         "\nsteamToken|" + id.steamToken + "\nhash2|" + id.hash2 + "\nmeta|" + login.server.meta + "\nfhash|" +
         std::to_string(kFHash) + "\n";
    s += "rid|" + id.rid + "\ndeviceVersion|0\ncountry|" + id.country + "\nhash|" + id.hash + "\nmac|" +
         id.mac + "\nwk|" + id.wk + "\nzf|" + id.zf + "\n";
    return s;
}

std::string BuildRedirectPacket(const LoginResult& login, const std::string& token,
                                const std::string& user, const std::string& doorId,
                                const std::string& uuid, const std::string& lmode,
                                const std::string& tankIdName) {
    const LoginIdentity& id = login.identity;
    if (login.provider) {
        std::string s = BuildProviderIdentityBody(id, ProviderProtocol(), login.server.meta);
        s += "lmode|" + lmode + "\n";
        s += "user|" + user + "\n";
        s += "token|" + token + "\n";
        s += "UUIDToken|" + uuid + "\n";
        if (!doorId.empty()) s += "doorID|" + doorId + "\n";
        s += "aat|2\n";
        return s;
    }
    const bool oauth = login.oauthFlow;
    std::string s;
    s += "tankIDName|" + tankIdName + "\n";
    s += "tankIDPass|\n";
    s += "requestedName|\n";
    s += "f|1\n";
    s += "protocol|211\n";
    s += "game_version|" + id.gameVersion + "\n";
    s += "fz|" + (oauth ? std::string("47142936") : id.fz) + "\n";
    s += "cbits|" + (oauth ? std::string("1536") : id.cbits) + "\n";
    s += "player_age|" + (oauth ? std::string("18") : id.playerAge) + "\n";
    s += "GDPR|" + (oauth ? std::string("1") : id.gdpr) + "\n";
    s += "FCMToken|\n";
    s += "category|" + id.category + "\n";
    s += "totalPlaytime|" + id.totalPlaytime + "\n";
    s += "klv|" + id.klv + "\n";
    s += "hash2|" + id.hash2 + "\n";
    s += "meta|" + login.server.meta + "\n";
    s += "fhash|" + std::to_string(kFHash) + "\n";
    s += "rid|" + id.rid + "\n";
    s += "platformID|" + (oauth ? std::string("0,1,1") : id.platformId) + "\n";
    s += "deviceVersion|0\n";
    s += "country|" + (oauth ? std::string("ma") : id.country) + "\n";
    s += "hash|" + id.hash + "\n";
    s += "mac|" + id.mac + "\n";
    s += "wk|" + id.wk + "\n";
    s += "zf|" + (oauth ? std::string("-821693372") : id.zf) + "\n";
    s += "lmode|" + lmode + "\n";
    s += "user|" + user + "\n";
    s += "token|" + token + "\n";
    s += "UUIDToken|" + uuid + "\n";
    if (!doorId.empty()) s += "doorID|" + doorId + "\n";
    s += "aat|2\n";
    return s;
}

GoogleLoginLink GenerateGoogleLoginLink() {
    GoogleLoginLink out;
    HttpClient client;
    ServerData server;
    if (!FetchServerData(client, server, out.error)) {
        out.error = "Failed server_data: " + out.error;
        return out;
    }
    std::string host = StripSchemeHost(server.loginUrl);
    if (host.empty()) host = kLoginHost;
    std::string url = kSchemeHttps + host + kDashboardPath + kValKey;
    std::vector<std::pair<std::string, std::string>> headers = {
        {"User-Agent", kDesktopUA},
        {"Accept", "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8"},
        {"Content-Type", "application/x-www-form-urlencoded"},
    };
    HttpResponse resp = client.Post(url, BuildGoogleDashboardBody(server.meta, out.rid, out.wk, out.mac), headers);
    if (!resp.ok) {
        out.error = "Google dashboard request failed: " + resp.error;
        return out;
    }
    if (resp.status < 200 || resp.status >= 300) {
        std::string detail = ShortBody(resp.body);
        out.error = "Google dashboard HTTP " + std::to_string(resp.status) + (detail.empty() ? "" : " - " + detail);
        return out;
    }
    out.url = FindGoogleRedirectLink(resp.body, host);
    if (out.url.empty()) {
        std::string detail = ShortBody(resp.body);
        out.error = "Google redirect link not found on dashboard" + (detail.empty() ? "" : ": " + detail);
    }
    return out;
}

std::string GenerateGoogleRedirectUrl(std::string& outError) {
    GoogleLoginLink link = GenerateGoogleLoginLink();
    outError = link.error;
    return link.url;
}

namespace {

bool HasUrlParam(const std::string& url, const std::string& key) {
    std::size_t q = url.find('?');
    if (q == std::string::npos) return false;
    std::string needle = key + "=";
    std::size_t pos = q + 1;
    while (pos < url.size()) {
        std::size_t amp = url.find('&', pos);
        std::size_t end = amp == std::string::npos ? url.size() : amp;
        std::string part = url.substr(pos, end - pos);
        if (part.size() > needle.size() && part.compare(0, needle.size(), needle) == 0) return true;
        if (amp == std::string::npos) break;
        pos = amp + 1;
    }
    return false;
}

std::string AppendLogonParams(const std::string& url, const std::string& rid, const std::string& wk) {
    if (url.find("/logon-name/") == std::string::npos) return url;
    bool hasRid = HasUrlParam(url, "rid");
    bool hasWk = HasUrlParam(url, "wk");
    if (hasRid && hasWk) return url;
    std::string out = url;
    if (!rid.empty() && !hasRid) {
        out += (out.find('?') == std::string::npos) ? "?" : "&";
        out += "rid=" + rid;
    }
    if (!wk.empty() && !hasWk) {
        out += (out.find('?') == std::string::npos) ? "?" : "&";
        out += "wk=" + wk;
    }
    return out;
}

}  // namespace

std::string FetchGoogleValidate(const std::string& urlIn, const std::string& rid, const std::string& wk) {
    std::string url = Trim(urlIn);
    std::string status, message, token, error;
    if (url.rfind("/", 0) == 0) url = std::string(kLoginOrigin) + url;
    url = AppendLogonParams(url, rid, wk);
    std::vector<std::pair<std::string, std::string>> headers = {
        {"User-Agent", kDesktopUA},
        {"Accept", "application/json,text/plain,*/*"},
        {"Accept-Language", "en-US,en;q=0.9"},
    };
    HttpClient client;
    HttpResponse resp;
    if (url.rfind(kSchemeHttp, 0) == 0 || url.rfind(kSchemeHttps, 0) == 0) {
        for (int i = 0; i < 8; ++i) {
            resp = client.Get(url, headers);
            if (!resp.ok) {
                error = resp.error;
                break;
            }
            if (resp.status >= 300 && resp.status < 400) {
                std::string loc = Trim(resp.Header("Location"));
                if (loc.empty()) break;
                if (loc.rfind(kSchemeHttp, 0) == 0 || loc.rfind(kSchemeHttps, 0) == 0) {
                    url = loc;
                } else if (loc[0] == '/') {
                    url = std::string(kLoginOrigin) + loc;
                } else {
                    url = kSchemeHttps + StripSchemeHost(url) + "/" + loc;
                }
                url = AppendLogonParams(url, rid, wk);
                continue;
            }
            if (resp.status < 200 || resp.status >= 300) {
                error = "HTTP " + std::to_string(resp.status);
            }
            break;
        }
    } else {
        error = "invalid validate url";
    }
    if (error.empty()) {
        std::string body = resp.body;
        std::size_t a = body.find('{');
        std::size_t b = body.rfind('}');
        if (a != std::string::npos && b != std::string::npos && b > a) body = body.substr(a, b - a + 1);
        auto m = ParseFlatJsonObject(body);
        status = JsonStr(m, "status");
        message = JsonStr(m, "message");
        token = JsonStr(m, "token");
        for (char& c : token) {
            if (c == '\r' || c == '\n') c = ' ';
        }
        if (token.empty() || (!status.empty() && Lower(status) != "success")) {
            token.clear();
            error = !message.empty() ? message : (!status.empty() ? status : "no token in response");
        }
    }
    std::string j = "{";
    j += "\"ok\":" + std::string(error.empty() && !token.empty() ? "true" : "false") + ",";
    j += "\"status\":\"" + JsonEscapeStr(status) + "\",";
    j += "\"message\":\"" + JsonEscapeStr(message) + "\",";
    j += "\"token\":\"" + JsonEscapeStr(token) + "\",";
    j += "\"error\":\"" + JsonEscapeStr(error) + "\"";
    j += "}";
    return j;
}

}  // namespace di::multibot
