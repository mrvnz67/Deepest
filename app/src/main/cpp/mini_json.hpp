#pragma once

#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>

namespace di::multibot {

inline std::string JsonEscapeStr(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 16);
    const std::size_t n = s.size();
    for (std::size_t i = 0; i < n;) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) {
            switch (c) {
                case '"': out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                default:
                    if (c < 32) {
                        char buf[8];
                        std::snprintf(buf, sizeof(buf), "\\u%04X", (unsigned)c);
                        out += buf;
                    } else {
                        out.push_back((char)c);
                    }
                    break;
            }
            ++i;
            continue;
        }
        // Only pass through strictly valid UTF-8 sequences. Stray high bytes (server
        // texts can contain them) would otherwise be lossily decoded by the JNI
        // UTF-16 conversion into arbitrary code points (even JSON control chars),
        // corrupting the snapshot JSON and wiping the bot list.
        int len = 0;
        unsigned int cp = 0;
        if ((c & 0xE0) == 0xC0) { len = 2; cp = c & 0x1F; }
        else if ((c & 0xF0) == 0xE0) { len = 3; cp = c & 0x0F; }
        else if ((c & 0xF8) == 0xF0) { len = 4; cp = c & 0x07; }
        bool ok = len > 0 && i + (std::size_t)len <= n;
        for (int k = 1; ok && k < len; ++k) {
            unsigned char cc = static_cast<unsigned char>(s[i + (std::size_t)k]);
            if ((cc & 0xC0) != 0x80) { ok = false; break; }
            cp = (cp << 6) | (cc & 0x3F);
        }
        if (ok) {
            if ((len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) || (len == 4 && cp < 0x10000) ||
                cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
                ok = false;
            }
        }
        if (ok) {
            out.append(s, i, (std::size_t)len);
            i += (std::size_t)len;
        } else {
            out += "?";
            ++i;
        }
    }
    return out;
}

inline std::string JsonUnescapeStr(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c != '\\' || i + 1 >= s.size()) { out += c; continue; }
        char e = s[++i];
        switch (e) {
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'u':
                if (i + 4 < s.size()) {
                    unsigned code = (unsigned)std::strtoul(s.substr(i + 1, 4).c_str(), nullptr, 16);
                    if (code <= 0x7F) out += (char)(code & 0xff);
                    else if (code <= 0x7FF) {
                        out += (char)(0xC0 | (code >> 6));
                        out += (char)(0x80 | (code & 0x3F));
                    } else {
                        out += (char)(0xE0 | (code >> 12));
                        out += (char)(0x80 | ((code >> 6) & 0x3F));
                        out += (char)(0x80 | (code & 0x3F));
                    }
                    i += 4;
                }
                break;
            default: out += e; break;
        }
    }
    return out;
}

inline std::map<std::string, std::string> ParseFlatJsonObject(const std::string& obj) {
    std::map<std::string, std::string> out;
    std::size_t i = 0;
    auto skipWs = [&]() {
        while (i < obj.size() && (obj[i] == ' ' || obj[i] == '\t' || obj[i] == '\r' || obj[i] == '\n' || obj[i] == ',')) ++i;
    };
    auto readStr = [&]() -> std::string {
        if (i >= obj.size() || obj[i] != '"') return std::string();
        ++i;
        std::string raw;
        while (i < obj.size()) {
            char c = obj[i++];
            if (c == '\\' && i < obj.size()) { raw += c; raw += obj[i++]; continue; }
            if (c == '"') break;
            raw += c;
        }
        return JsonUnescapeStr(raw);
    };
    while (i < obj.size()) {
        skipWs();
        if (i >= obj.size()) break;
        if (obj[i] != '"') { ++i; continue; }
        std::string key = readStr();
        while (i < obj.size() && (obj[i] == ' ' || obj[i] == '\t' || obj[i] == '\r' || obj[i] == '\n')) ++i;
        if (i >= obj.size() || obj[i] != ':') continue;
        ++i;
        while (i < obj.size() && (obj[i] == ' ' || obj[i] == '\t' || obj[i] == '\r' || obj[i] == '\n')) ++i;
        if (i >= obj.size()) break;
        std::string val;
        if (obj[i] == '"') {
            val = readStr();
        } else {
            std::size_t st = i;
            while (i < obj.size() && obj[i] != ',' && obj[i] != '}' && obj[i] != '\r' && obj[i] != '\n') ++i;
            val = obj.substr(st, i - st);
            while (!val.empty() && (val.back() == ' ' || val.back() == '\t')) val.pop_back();
        }
        if (!key.empty()) out[key] = val;
    }
    return out;
}

inline bool JsonBool(const std::map<std::string, std::string>& m, const char* key, bool def) {
    auto it = m.find(key);
    if (it == m.end()) return def;
    return it->second == "true" || it->second == "1";
}

inline int JsonInt(const std::map<std::string, std::string>& m, const char* key, int def) {
    auto it = m.find(key);
    if (it == m.end() || it->second.empty()) return def;
    return std::atoi(it->second.c_str());
}

inline std::string JsonStr(const std::map<std::string, std::string>& m, const char* key, const std::string& def = std::string()) {
    auto it = m.find(key);
    if (it == m.end()) return def;
    return it->second;
}

}  // namespace di::multibot
