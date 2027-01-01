#include "bot_engine.hpp"

#include "gt_login.hpp"
#include "gt_protocol.hpp"
#include "compat.hpp"
#include "itemdb.hpp"
#include "socks5_udp.hpp"

#include <enet/enet.h>
extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace di::multibot {

namespace {

using Clock = std::chrono::steady_clock;

std::once_flag gEnetOnce;
bool gEnetOk = false;

bool EnsureEnet() {
    std::call_once(gEnetOnce, []() { gEnetOk = enet_initialize() == 0; });
    return gEnetOk;
}

void EmitLuaText(BotRuntime& runtime, uint8_t msgType, const std::string& text) {
    BotLuaEvent ev;
    ev.type = BotLuaEventType::Text;
    ev.msgType = msgType;
    ev.text = text;
    runtime.PushLuaEvent(std::move(ev));
}

void EmitLuaRaw(BotRuntime& runtime, bool incoming, const GameUpdatePacket& pkt) {
    BotLuaEvent ev;
    ev.type = incoming ? BotLuaEventType::RawIncoming : BotLuaEventType::RawOutgoing;
    auto bytes = pkt.ToBytes();
    if (bytes.size() >= 56) std::memcpy(ev.tank.data(), bytes.data(), 56);
    if (pkt.flags & kFlagExtended) ev.data = pkt.extraData;
    runtime.PushLuaEvent(std::move(ev));
}

void EmitLuaVarlist(BotRuntime& runtime, const std::vector<uint8_t>& data) {
    BotLuaEvent ev;
    ev.type = BotLuaEventType::Varlist;
    ev.data = data;
    runtime.PushLuaEvent(std::move(ev));
}

void EmitLuaJoinWorld(BotRuntime& runtime) {
    BotLuaEvent ev;
    ev.type = BotLuaEventType::JoinWorld;
    runtime.PushLuaEvent(std::move(ev));
}

bool ParseProxyConfig(const std::string& raw, nxrth::net::Socks5Config& out);
bool IsSocksProxy(const std::string& raw);

class EnetClient {
public:
    EnetClient() = default;
    ~EnetClient() { Destroy(); }
    EnetClient(const EnetClient&) = delete;
    EnetClient& operator=(const EnetClient&) = delete;

    bool Create(const std::string& proxyRaw = std::string(), std::string* error = nullptr) {
        if (!EnsureEnet()) return false;
        if (!Trim(proxyRaw).empty() && IsSocksProxy(proxyRaw)) {
            nxrth::net::Socks5Config cfg;
            if (!ParseProxyConfig(proxyRaw, cfg)) {
                if (error) *error = "invalid proxy format";
                return false;
            }
            for (int attempt = 0; attempt < 4; ++attempt) {
                try {
                    auto relay = std::make_unique<nxrth::net::Socks5UdpSocket>(
                        nxrth::net::Socks5UdpSocket::bind_through_proxy(cfg));
                    ENetAddress bind{};
                    bind.host = ENET_HOST_ANY;
                    bind.port = 0;
                    ENetHost* h = enet_host_create(&bind, 1, 2, 0, 0);
                    if (h) {
                        enet_host_compress_with_range_coder(h);
                        h->checksum = enet_crc32;
                        h->usingNewPacket = 1;
                        nxrth::net::socks5_relay_register(
                            static_cast<std::intptr_t>(h->socket), relay->relay_addr(),
                            relay->relay_addr_len());
                        host_ = h;
                        relay_ = std::move(relay);
                        return true;
                    }
                } catch (const std::exception& e) {
                    if (error) *error = e.what();
                }
                if (attempt < 3) std::this_thread::sleep_for(std::chrono::milliseconds(300));
            }
            if (error && error->empty()) *error = "proxy connect failed";
            return false;
        }
        ENetAddress bind{};
        bind.host = ENET_HOST_ANY;
        bind.port = 0;
        host_ = enet_host_create(&bind, 1, 2, 0, 0);
        if (!host_) return false;
        enet_host_compress_with_range_coder(host_);
        host_->checksum = enet_crc32;
        host_->usingNewPacket = 1;
        return true;
    }

    bool Connect(const std::string& hostName, std::uint16_t port, ENetPeer*& peer) {
        if (!host_) return false;
        ENetAddress address{};
        address.port = port;
        if (enet_address_set_host(&address, hostName.c_str()) != 0) return false;
        peer = enet_host_connect(host_, &address, 2, 0);
        return peer != nullptr;
    }

    int Service(ENetEvent& event, std::uint32_t timeoutMs) {
        if (!host_) return -1;
        return enet_host_service(host_, &event, timeoutMs);
    }

    bool Send(ENetPeer* peer, const std::vector<std::uint8_t>& payload, bool reliable) {
        if (!host_ || !peer || payload.empty()) return false;
        ENetPacket* packet = enet_packet_create(payload.data(), payload.size(),
                                                reliable ? ENET_PACKET_FLAG_RELIABLE : 0);
        if (!packet) return false;
        if (enet_peer_send(peer, 0, packet) != 0) {
            enet_packet_destroy(packet);
            return false;
        }
        return true;
    }

    void Destroy() {
        if (host_) {
            nxrth::net::socks5_relay_unregister(static_cast<std::intptr_t>(host_->socket));
            enet_host_destroy(host_);
            host_ = nullptr;
        }
        relay_.reset();
    }

private:
    ENetHost* host_ = nullptr;
    std::unique_ptr<nxrth::net::Socks5UdpSocket> relay_;
};

struct RedirectInfo {
    std::string server;
    std::uint16_t port = 0;
    std::string token;
    std::string user;
    std::string door = "0";
    std::string uuid;
    std::string lmode;
    std::string tankIdName;
};

bool SleepStop(BotRuntime& runtime, int milliseconds) {
    const auto end = Clock::now() + std::chrono::milliseconds(milliseconds);
    while (Clock::now() < end) {
        if (runtime.stopRequested.load()) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return !runtime.stopRequested.load();
}

std::string OneLine(std::string text, std::size_t maxLen) {
    for (char& c : text) {
        if (c == '\r' || c == '\n' || c == '\t') c = ' ';
    }
    text = Trim(text);
    if (text.size() > maxLen) text = text.substr(0, maxLen) + "...";
    return text;
}

bool ParseU64(const std::string& text, unsigned long long& out) {
    std::string s = Trim(text);
    if (s.empty()) return false;
    errno = 0;
    char* end = nullptr;
    unsigned long long value = std::strtoull(s.c_str(), &end, 10);
    if (errno != 0 || end == s.c_str()) return false;
    while (*end && std::isspace(static_cast<unsigned char>(*end))) ++end;
    if (*end) return false;
    out = value;
    return true;
}

bool ParseI64(const std::string& text, long long& out) {
    std::string s = Trim(text);
    if (s.empty()) return false;
    errno = 0;
    char* end = nullptr;
    long long value = std::strtoll(s.c_str(), &end, 10);
    if (errno != 0 || end == s.c_str()) return false;
    while (*end && std::isspace(static_cast<unsigned char>(*end))) ++end;
    if (*end) return false;
    out = value;
    return true;
}

bool ParsePort(const std::string& text, std::uint16_t& out) {
    unsigned long long value = 0;
    if (!ParseU64(text, value) || value == 0 || value > 65535) return false;
    out = static_cast<std::uint16_t>(value);
    return true;
}

bool ParseProxyConfig(const std::string& raw, nxrth::net::Socks5Config& out) {
    std::string s = Trim(raw);
    if (s.empty()) return false;
    std::size_t scheme = s.find("://");
    if (scheme != std::string::npos) s = s.substr(scheme + 3);
    std::vector<std::string> parts;
    std::size_t pos = 0;
    while (pos <= s.size()) {
        std::size_t colon = s.find(':', pos);
        if (colon == std::string::npos) {
            parts.push_back(s.substr(pos));
            break;
        }
        parts.push_back(s.substr(pos, colon - pos));
        pos = colon + 1;
    }
    if (parts.size() < 2) return false;
    std::string host = Trim(parts[0]);
    std::uint16_t port = 0;
    if (!ParsePort(Trim(parts[1]), port)) return false;
    if (host.empty()) return false;
    out = nxrth::net::Socks5Config{};
    out.host = host;
    out.port = port;
    if (parts.size() >= 4) {
        std::string user = Trim(parts[2]);
        std::string pass = parts[3];
        for (std::size_t i = 4; i < parts.size(); ++i) pass += ":" + parts[i];
        if (!user.empty() && !pass.empty()) {
            out.username = user;
            out.password = pass;
        }
    }
    return true;
}

bool IsSocksProxy(const std::string& raw) {
    std::string s = Lower(Trim(raw));
    if (s.find("socks") != std::string::npos) return true;
    if (s.find("http") != std::string::npos) return false;
    std::size_t scheme = s.find("://");
    if (scheme != std::string::npos) s = s.substr(scheme + 3);
    std::size_t c1 = s.find(':');
    if (c1 == std::string::npos) return false;
    std::size_t c2 = s.find(':', c1 + 1);
    std::string port = c2 == std::string::npos ? s.substr(c1 + 1) : s.substr(c1 + 1, c2 - c1 - 1);
    return port == "1080" || port == "1081" || port == "9050";
}

std::unordered_map<std::string, std::string> ParsePipeFields(const std::string& text) {
    std::unordered_map<std::string, std::string> out;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        std::size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(pos, end - pos);
        std::size_t bar = line.find('|');
        if (bar != std::string::npos) {
            std::string key = Trim(line.substr(0, bar));
            if (!key.empty()) out[key] = Trim(line.substr(bar + 1));
        }
        if (end == text.size()) break;
        pos = end + 1;
    }
    return out;
}

bool ResolveRedirect(const VariantList& vl, std::string& cachedToken, std::string& cachedUuid,
                     RedirectInfo& out) {
    std::uint16_t port = 0;
    if (!ParsePort(vl.ArgString(1), port)) return false;

    std::string rawToken = Trim(vl.ArgString(2));
    std::string token;
    long long tokenNumber = 0;
    if (ParseI64(rawToken, tokenNumber) && tokenNumber < 0) {
        token = cachedToken.empty() ? rawToken : cachedToken;
    } else {
        if (!rawToken.empty()) cachedToken = rawToken;
        token = rawToken;
    }

    std::string user = Trim(vl.ArgString(3));
    std::string serverText = vl.ArgString(4);
    std::int32_t lmode = vl.ArgInt(5);
    std::string tankId = Trim(vl.ArgString(6));

    std::string serverPart = serverText;
    std::string part1;
    std::string part2;
    std::size_t p0 = serverText.find('|');
    if (p0 != std::string::npos) {
        serverPart = serverText.substr(0, p0);
        std::size_t p1 = serverText.find('|', p0 + 1);
        if (p1 == std::string::npos) {
            part1 = serverText.substr(p0 + 1);
        } else {
            part1 = serverText.substr(p0 + 1, p1 - p0 - 1);
            part2 = serverText.substr(p1 + 1);
        }
    }

    std::string server = Trim(serverPart);
    std::string door = Trim(part1);
    if (door.empty()) door = "0";
    std::string rawUuid = Trim(part2);
    std::string uuid;
    if (rawUuid.empty() || rawUuid == "-1") {
        uuid = cachedUuid.empty() ? rawUuid : cachedUuid;
    } else {
        cachedUuid = rawUuid;
        uuid = rawUuid;
    }
    if (server.empty() || token.empty()) return false;

    out.server = server;
    out.port = port;
    out.token = token;
    out.user = user;
    out.door = door;
    out.uuid = uuid;
    out.lmode = std::to_string(lmode);
    out.tankIdName = tankId;
    return true;
}

void SendJoinRequest(EnetClient& client, ENetPeer* peer, const std::string& world) {
    std::string worldName = Trim(world);
    std::string worldId = "0";
    std::size_t bar = worldName.find(':');
    if (bar == std::string::npos) bar = worldName.find('|');
    if (bar != std::string::npos) {
        worldId = Trim(worldName.substr(bar + 1));
        worldName = Trim(worldName.substr(0, bar));
        if (worldId.empty()) worldId = "0";
    }
    std::string message = "action|join_request\nname|" + worldName + "|" + worldId + "\ninvitedWorld|0\n";
    client.Send(peer, MakeGameMessagePacket(message), true);
}

void SendPingReply(EnetClient& client, ENetPeer* peer, const GameUpdatePacket& request,
                   Clock::time_point start, bool inWorld, std::uint32_t hackType,
                   std::uint8_t buildLength, std::uint8_t punchLength, float velocity,
                   float gravity) {
    std::uint32_t elapsed = static_cast<std::uint32_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count());
    float bx = buildLength == 0 ? 2.0f : static_cast<float>(buildLength);
    float by = punchLength == 0 ? 2.0f : static_cast<float>(punchLength);
    GameUpdatePacket reply;
    reply.packetType = static_cast<std::uint8_t>(GamePacketType::PingReply);
    reply.targetNetId = HashString(std::to_string(request.value));
    reply.value = elapsed;
    reply.vectorX = bx * 32.0f;
    reply.vectorY = by * 32.0f;
    if (inWorld) {
        reply.netId = hackType;
        reply.vectorX2 = velocity;
        reply.vectorY2 = gravity;
    }
    client.Send(peer, MakeGamePacket(reply), true);
}

struct BotDrop {
    std::uint32_t netId = 0;
    int itemId = 0;
    int x = 0;
    int y = 0;
    float px = 0.0f;
    float py = 0.0f;
    bool hasPos = false;
    int amount = 1;
    std::uint64_t seenAt = 0;
};

constexpr int kGeigerDeadCounterId = 2286;
constexpr int kGeigerItemId = 2204;
constexpr int kGeigerRechargeMin = 30;
constexpr int kGeigerSignalWaitMs = 4200;
constexpr int kGeigerSettleMs = 700;
constexpr int kGeigerMaxSteps = 70;
constexpr int kGeigerPickupScanMs = 3000;
constexpr int kGeigerPickupEmptyScans = 12;
constexpr int kGeigerMinY = 0;
constexpr int kGeigerMaxY = 53;
constexpr int kGeigerWorldWidth = 100;
constexpr const char* kGeigerDropIds = "2242, 2244";
constexpr int kGhostNpcType = 11;
constexpr int kGhostTrapItemId = 3720;
constexpr int kGhostRewardItemId = 3722;
constexpr int kGhostTrapSeedItemId = 3721;
constexpr int kGhostPlaceOffsetY = 2;
constexpr int kGhostMoveDelayMs = 500;
constexpr int kGhostPunchDelayMs = 300;
constexpr int kGhostPlaceDelayMs = 100;
constexpr int kGhostRewardLimit = 20;

bool GeigerF32Close(float a, float b) {
    return std::fabs(a - b) <= 0.01f;
}

bool GeigerDecodeSignal(const GameUpdatePacket& pkt, int& outX, int& outY, int& outRawArea) {
    const std::uint8_t pt = pkt.packetType;
    if (pt != static_cast<std::uint8_t>(GamePacketType::SendParticleEffect) &&
        pt != static_cast<std::uint8_t>(GamePacketType::SendParticleEffectV2)) {
        return false;
    }
    if (pkt.animationType != 114) return false;
    if (!GeigerF32Close(pkt.vectorY2, 114.0f)) return false;
    const float ra = std::round(pkt.vectorX2);
    if (!GeigerF32Close(pkt.vectorX2, ra)) return false;
    const int rai = static_cast<int>(ra);
    if (rai < 0 || rai > 3) return false;
    if (!std::isfinite(pkt.vectorX) || pkt.vectorX < 10.0f) return false;
    if (!std::isfinite(pkt.vectorY) || pkt.vectorY < 17.0f) return false;
    outX = static_cast<int>(std::max(0.0f, std::round((pkt.vectorX - 10.0f) / 32.0f)));
    outY = static_cast<int>(std::max(0.0f, std::round((pkt.vectorY - 17.0f) / 32.0f)));
    outRawArea = rai;
    return true;
}

std::vector<std::string> GeigerParseWorlds(const std::string& csv) {
    std::vector<std::string> out;
    std::string cur;
    auto flush = [&]() {
        std::string entry = Trim(cur);
        cur.clear();
        if (entry.empty()) return;
        std::size_t split = std::string::npos;
        const std::size_t colon = entry.find(':');
        const std::size_t pipe = entry.find('|');
        split = colon == std::string::npos ? pipe : (pipe == std::string::npos ? colon : std::min(colon, pipe));
        std::string name = split == std::string::npos ? entry : entry.substr(0, split);
        std::string door = split == std::string::npos ? std::string() : Trim(entry.substr(split + 1));
        name = NormalizeWorldName(Trim(name));
        if (name.empty()) return;
        out.push_back(door.empty() ? name : (name + "|" + door));
    };
    for (char c : csv) {
        if (c == ',' || c == '\n' || c == ';') flush();
        else cur.push_back(c);
    }
    flush();
    return out;
}

std::unordered_set<int> GeigerBuildPrizeIds(const std::string& extraCsv) {
    static const char* const kNames[] = {
        "Star Fuel", "Nuclear Fuel", "Radioactive Chemical",
        "Orange Stuff", "Purple Stuff", "Blue Stuff", "Green Stuff", "Red Stuff", "White Stuff",
        "Black Stuff",
        "Green Crystal", "Blue Crystal", "Red Crystal", "White Crystal", "Black Crystal",
        "Glowstick", "D Battery", "Geiger Charger", "Nerd Hair",
        "Green Geiger V-Neck", "Blue Geiger V-Neck", "Purple Geiger V-Neck", "Orange Geiger V-Neck",
        "Hazmat Helmet", "Hazmat Suit", "Hazmat Pants", "Hazmat Boots", "Digital Sign",
        "Anime Female Hair", "Anime Male Hair",
        "Ruby Shard", "Tree Decorations", "Rave Haze Light", "Retro Record Block", "Shamrock Lights",
        "Neon Wings", "Cosmic Force", "Sakura's Revenge", "Shattered Spear", "UbiToken",
        "Uranium Block",
        "Easter Egg - Rainbow", "Golden Egg Shard - Middle",
    };
    std::unordered_set<int> ids;
    for (const char* nm : kNames) {
        std::uint32_t id = 0;
        if (di::ItemDbId(nm, &id) && id > 0 && id <= 65535) ids.insert(static_cast<int>(id));
    }
    std::string tok;
    auto flush = [&]() {
        if (tok.empty()) return;
        try {
            int id = std::stoi(tok);
            if (id > 0 && id <= 65535) ids.insert(id);
        } catch (...) {}
        tok.clear();
    };
    for (char c : extraCsv) {
        if (std::isdigit(static_cast<unsigned char>(c))) tok.push_back(c);
        else flush();
    }
    flush();
    return ids;
}

struct GeigerPoint {
    int x = 0;
    int y = 0;
};

struct GeigerObs {
    bool has = false;
    int area = 0;
    int x = 0;
    int y = 0;
};

struct GeigerSearchState {
    std::vector<GeigerPoint> candidates;
    std::unordered_map<std::uint32_t, int> history;
    bool lastObsValid = false;
    GeigerObs lastObs;
    int gridMinY = 0;
    int gridMaxY = 53;
    int gridWidth = 100;
    int steps = 0;
    bool active = false;
    int noSignalProbes = 0;
    int signalRefreshAttempts = 0;

    static double Dist2(int px, int py, int ox, int oy) {
        const double dx = static_cast<double>(px) - static_cast<double>(ox);
        const double dy = static_cast<double>(py) - static_cast<double>(oy);
        return dx * dx + dy * dy;
    }
    static std::uint32_t Key(int x, int y) {
        return (static_cast<std::uint32_t>(x & 0xFFFF) << 16) | static_cast<std::uint32_t>(y & 0xFFFF);
    }
    static int Classify(double d2) {
        if (d2 <= 16.0) return 4;
        if (d2 <= 56.25) return 2;
        if (d2 <= 225.0) return 1;
        if (d2 <= 900.0) return 0;
        return -1;
    }
    static void Band(int area, double& min2, double& max2) {
        switch (area) {
            case 0: min2 = 225.0; max2 = 900.0; break;
            case 1: min2 = 56.25; max2 = 225.0; break;
            case 2: min2 = 16.0; max2 = 56.25; break;
            default: min2 = 0.0; max2 = 16.0; break;
        }
    }

    void resetHunt() {
        active = false;
        candidates.clear();
        history.clear();
        lastObsValid = false;
        steps = 0;
        noSignalProbes = 0;
    }
    void fillGrid() {
        candidates.clear();
        if (gridWidth < 1 || gridMaxY < gridMinY) return;
        candidates.reserve(static_cast<std::size_t>(gridWidth) *
                           static_cast<std::size_t>(gridMaxY - gridMinY + 1));
        for (int x = 0; x < gridWidth; ++x) {
            for (int y = gridMinY; y <= gridMaxY; ++y) candidates.push_back({x, y});
        }
    }
    void resetCandidates(int w, int h, int minY, int maxYCap, int widthCap) {
        int W = w > 0 ? w : widthCap;
        int H = h > 0 ? h : (maxYCap + 1);
        gridWidth = std::max(1, std::min(W, std::max(4, widthCap)));
        gridMinY = std::max(0, minY);
        gridMaxY = std::max(gridMinY, std::min(H - 1, maxYCap));
        fillGrid();
    }
    void applyObs(const GeigerObs& obs, bool rebased = false) {
        std::vector<GeigerPoint> kept;
        kept.reserve(candidates.size());
        if (!obs.has) {
            for (const auto& p : candidates) {
                if (Dist2(p.x, p.y, obs.x, obs.y) > 900.0) kept.push_back(p);
            }
        } else {
            double min2 = 0.0, max2 = 16.0;
            Band(obs.area, min2, max2);
            for (const auto& p : candidates) {
                const double d = Dist2(p.x, p.y, obs.x, obs.y);
                if (d >= min2 && d <= max2) kept.push_back(p);
            }
        }
        if (kept.empty()) {
            if (!rebased) {
                fillGrid();
                applyObs(obs, true);
                return;
            }
            lastObsValid = true;
            lastObs = obs;
            return;
        }
        candidates.swap(kept);
        lastObsValid = true;
        lastObs = obs;
    }
    GeigerPoint centroid() const {
        if (candidates.empty()) return {0, 0};
        std::uint64_t sx = 0, sy = 0;
        for (const auto& p : candidates) {
            sx += static_cast<std::uint64_t>(p.x);
            sy += static_cast<std::uint64_t>(p.y);
        }
        return {static_cast<int>(sx / candidates.size()), static_cast<int>(sy / candidates.size())};
    }
    std::vector<GeigerPoint> buildProbePoints(const GeigerPoint& anchor, int sig) const {
        int r = 30, step = 8;
        if (sig == 1) { r = 15; step = 4; }
        else if (sig == 2) { r = 8; step = 2; }
        else if (sig == 4) { r = 4; step = 1; }
        std::vector<GeigerPoint> pts;
        std::unordered_set<std::uint32_t> seen;
        auto add = [&](int x, int y) {
            x = std::clamp(x, 0, std::max(0, gridWidth - 1));
            y = std::clamp(y, gridMinY, std::max(gridMinY, gridMaxY));
            GeigerPoint p{x, y};
            if (seen.insert(Key(x, y)).second) pts.push_back(p);
        };
        const int r2 = r * r;
        for (int dy = -r; dy <= r; dy += step) {
            for (int dx = -r; dx <= r; dx += step) {
                if (dx * dx + dy * dy <= r2) add(anchor.x + dx, anchor.y + dy);
            }
        }
        if (candidates.size() <= 24) {
            for (const auto& c : candidates) {
                add(c.x, c.y);
                add(c.x + 1, c.y);
                add(c.x - 1, c.y);
                add(c.x, c.y + 1);
                add(c.x, c.y - 1);
            }
        }
        if (pts.empty()) pts.push_back(anchor);
        return pts;
    }
    double scoreProbe(const GeigerPoint& p, const GeigerObs& focus) const {
        double nil = 0, red = 0, yellow = 0, green = 0, rapid = 0;
        for (const auto& src : candidates) {
            switch (Classify(Dist2(p.x, p.y, src.x, src.y))) {
                case 4: rapid += 1; break;
                case 2: green += 1; break;
                case 1: yellow += 1; break;
                case 0: red += 1; break;
                default: nil += 1; break;
            }
        }
        const double total = std::max(1.0, static_cast<double>(candidates.size()));
        const double biggest = std::max({nil, red, yellow, green, rapid});
        double closeBonus = (rapid * 0.65 + green * 0.35 + yellow * 0.08) / total;
        double badPenalty = (nil * 0.30 + red * 0.16) / total;
        if (focus.has) {
            if (focus.area == 0) {
                badPenalty = nil * 0.35 / total;
            } else if (focus.area == 4) {
                closeBonus = (rapid * 0.9 + green * 0.15) / total;
                badPenalty = (yellow * 0.20 + red * 0.45 + nil * 0.65) / total;
            }
        }
        auto it = history.find(Key(p.x, p.y));
        const double repeat = (it != history.end() ? it->second : 0) * 0.18;
        const double move = std::sqrt(Dist2(p.x, p.y, focus.x, focus.y)) * 0.012;
        return biggest / total + badPenalty - closeBonus + repeat + move;
    }
    GeigerPoint chooseProbe() {
        if (candidates.empty()) return {0, 0};
        GeigerPoint anchor;
        int sig = 0;
        GeigerObs focus;
        if (lastObsValid && lastObs.has) {
            anchor = {lastObs.x, lastObs.y};
            sig = lastObs.area;
            focus = lastObs;
        } else {
            anchor = centroid();
            focus = GeigerObs{false, 0, anchor.x, anchor.y};
        }
        const auto probes = buildProbePoints(anchor, sig);
        GeigerPoint best = probes.front();
        double bestScore = std::numeric_limits<double>::infinity();
        for (const auto& pt : probes) {
            const double s = scoreProbe(pt, focus);
            if (s < bestScore) { bestScore = s; best = pt; }
        }
        history[Key(best.x, best.y)] += 1;
        return best;
    }
    void penalize(int x, int y, int amount) {
        history[Key(x, y)] += amount;
    }
};

bool TileNeedsExtra(std::uint16_t fg)
{
    di::ItemInfoFull info{};
    if (!di::ItemDbInfo(fg, &info)) return false;
    std::string t = di::ItemDbTypeName(info.Type);
    t = Lower(t);
    return t == "lock" || t == "door" || t == "vending" || t == "displayblock";
}

bool IsVendTileId(int fg)
{
    di::ItemInfoFull info{};
    if (fg <= 0 || !di::ItemDbInfo(static_cast<uint32_t>(fg), &info)) return false;
    return Lower(di::ItemDbTypeName(info.Type)) == "vending";
}

bool SkipTileString(const std::uint8_t* data, std::size_t len, std::size_t& o)
{
    if (o + 2 > len) return false; 
    std::uint16_t sl = 0;
    std::memcpy(&sl, data + o, 2);
    o += 2;
    if (o + sl > len) return false;
    o += sl;
    return true;
} 

bool SkipTileExtra(const std::uint8_t* data, std::size_t len, std::size_t& o, std::uint16_t fg, std::uint16_t version)
{
    if (o + 1 > len) return false;
    std::uint8_t t = data[o++];
    switch (t) {
        case 1: if (!SkipTileString(data, len, o)) return false; if (o + 1 > len) return false; o += 1; break;
        case 2: if (!SkipTileString(data, len, o)) return false; if (o + 4 > len) return false; o += 4; break;
        case 3: {
            if (o + 9 > len) return false;
            std::uint32_t asz = 0;
            std::memcpy(&asz, data + o + 5, 4);
            if (asz > 100000) return false;
            o += 9 + (std::size_t)asz * 4;
            if (o + 8 > len) return false;
            o += 8;
            if (fg == 5814) { if (o + 16 > len) return false; o += 16; }
            break;
        }
        case 4: if (o + 5 > len) return false; o += 5; break;
        case 8: if (o + 1 > len) return false; o += 1; break;
        case 9: if (o + 4 > len) return false; o += 4; if (fg == 5318 || (fg == 10656 && version >= 17)) { if (o + 4 > len) return false; o += 4; } break;
        case 10: if (o + 5 > len) return false; o += 5; break;
        case 11: if (o + 4 > len) return false; o += 4; if (!SkipTileString(data, len, o)) return false; break;
        case 15: if (o + 4 > len) return false; o += 4; break;
        case 17: if (o + 1 > len) return false; o += 1; break;
        case 18: if (o + 5 > len) return false; o += 5; break;
        case 20: if (!SkipTileString(data, len, o)) return false; break;
        case 21: if (o + 9 > len) return false; o += 9; break;
        case 23: if (o + 4 > len) return false; o += 4; break;
        case 24: if (o + 8 > len) return false; o += 8; break;
        case 25: {
            if (o + 5 > len) return false;
            std::uint32_t n = 0; std::memcpy(&n, data + o + 1, 4);
            if (n > 100000) return false;
            o += 5 + (std::size_t)n * 4;
            break;
        }
        case 28: if (o + 6 > len) return false; o += 6; break;
        case 32: if (o + 4 > len) return false; o += 4; break;
        case 33: if (!SkipTileString(data, len, o)) return false; break;
        case 36: if (!SkipTileString(data, len, o)) return false; if (o + 12 > len) return false; o += 12; break;
        case 40: if (o + 4 > len) return false; o += 4; break;
        case 44: {
            if (o + 9 > len) return false;
            std::uint32_t asz = 0; std::memcpy(&asz, data + o + 5, 4);
            if (asz > 100000) return false;
            o += 9 + (std::size_t)asz * 4;
            break;
        }
        case 57: if (o + 4 > len) return false; o += 4; break;
        case 14: if (!SkipTileString(data, len, o)) return false; if (o + 23 > len) return false; o += 23; break;
        case 19: if (o + 18 > len) return false; o += 18; break;
        case 27: case 39: if (o + 4 > len) return false; o += 4; break;
        case 30: if (o + 5 > len) return false; o += 5; break;
        case 35: if (o + 4 > len) return false; o += 4; if (!SkipTileString(data, len, o)) return false; break;
        case 42: if (o + 21 > len) return false; o += 21; break;
        case 43: if (o + 16 > len) return false; o += 16; break;
        case 48: if (!SkipTileString(data, len, o)) return false; if (o + 26 > len) return false; o += 26; break;
        case 49: if (o + 9 > len) return false; o += 9; break;
        case 55: {
            if (o + 4 > len) return false;
            std::uint32_t n = 0; std::memcpy(&n, data + o, 4);
            if (n > 100000) return false;
            o += 4 + (std::size_t)n * 4;
            if (o + 16 > len) return false;
            o += 16;
            break;
        }
        case 56: if (!SkipTileString(data, len, o)) return false; if (o + 4 > len) return false; o += 4; break;
        case 61: if (o + 35 > len) return false; o += 35; break;
        case 62: if (o + 14 > len) return false; o += 14; break;
        case 63: {
            if (o + 4 > len) return false;
            std::uint32_t n = 0; std::memcpy(&n, data + o, 4);
            if (n > 100000) return false;
            o += 4 + (std::size_t)n * 15;
            if (o + 8 > len) return false;
            o += 8;
            break;
        }
        case 65: if (o + 17 > len) return false; o += 17; break;
        case 66: if (o + 1 > len) return false; o += 1; break;
        case 69: if (o + 16 > len) return false; o += 16; break;
        case 71: if (o + 44 > len) return false; o += 44; break;
        case 72: if (o + 12 > len) return false; o += 12; break;
        case 73: if (o + 4 > len) return false; o += 4; break;
        case 75: if (o + 312 > len) return false; o += 312; break;
        case 77: {
            if (o + 8 > len) return false; o += 4;
            std::uint32_t n = 0; std::memcpy(&n, data + o, 4);
            if (n > 100000) return false;
            o += 4 + (std::size_t)n * 4;
            break;
        }
        case 81: if (o + 8 > len) return false; o += 8; break;
        default: break;
    }
    return true;
}

bool ReadTileString(const std::uint8_t* data, std::size_t len, std::size_t& o, std::string& out)
{
    if (o + 2 > len) return false;
    std::uint16_t sl = 0;
    std::memcpy(&sl, data + o, 2);
    o += 2;
    if (o + sl > len) return false;
    out.assign(reinterpret_cast<const char*>(data + o), sl);
    o += sl;
    return true;
}

bool TreeInfoReady(std::uint16_t fg, int growth)
{
    di::ItemInfoFull fi{};
    if (!di::ItemDbInfo(fg, &fi) || fi.GrowTime == 0) return false;
    return growth >= 0 && static_cast<std::uint32_t>(growth) >= fi.GrowTime;
}

bool ParseTileExtraInfo(const std::uint8_t* data, std::size_t len, std::size_t& o,
                        std::uint16_t fg, std::uint16_t version, BotTileExtraInfo& info)
{
    info = BotTileExtraInfo{};
    if (o + 1 > len) return false;
    std::uint8_t t = data[o];
    if (t == 1) {
        o++;
        if (!ReadTileString(data, len, o, info.label)) return false;
        if (o + 1 > len) return false;
        info.type = 1;
        info.flags = data[o++];
        return true;
    }
    if (t == 2) {
        o++;
        if (!ReadTileString(data, len, o, info.label)) return false;
        if (o + 4 > len) return false;
        info.type = 2;
        o += 4;
        return true;
    }
    if (t == 3) {
        o++;
        if (o + 9 > len) return false;
        info.type = 3;
        info.flags = data[o];
        std::uint32_t owner = 0, asz = 0;
        std::memcpy(&owner, data + o + 1, 4);
        std::memcpy(&asz, data + o + 5, 4);
        if (asz > 100000) return false;
        info.owner = static_cast<int>(owner);
        o += 9;
        if (o + (std::size_t)asz * 4 + 8 > len) return false;
        for (std::uint32_t i = 0; i < asz; ++i) {
            std::uint32_t uid = 0;
            std::memcpy(&uid, data + o, 4);
            info.adminList[static_cast<int>(uid)] = 1;
            o += 4;
        }
        o += 8;
        if (fg == 5814) { if (o + 16 > len) return false; o += 16; }
        return true;
    }
    if (t == 4) {
        o++;
        if (o + 5 > len) return false;
        std::uint32_t age = 0;
        std::memcpy(&age, data + o, 4);
        info.type = 4;
        info.growth = static_cast<int>(age);
        info.fruitCount = data[o + 4];
        info.flags = info.fruitCount;
        info.ready = TreeInfoReady(fg, info.growth);
        o += 5;
        return true;
    }
    if (t == 24) {
        o++;
        if (o + 8 > len) return false;
        std::uint32_t itemId = 0;
        std::int32_t price = 0;
        std::memcpy(&itemId, data + o, 4);
        std::memcpy(&price, data + o + 4, 4);
        info.type = 24;
        info.itemId = static_cast<int>(itemId);
        info.itemPrice = static_cast<int>(price);
        o += 8;
        return true;
    }
    if (!SkipTileExtra(data, len, o, fg, version)) return false;
    info.type = t;
    return true;
}

bool ParseMapData(const std::vector<std::uint8_t>& extra, int& outW, int& outH, int& outVersion,
                  std::vector<std::uint16_t>& outTiles, std::vector<std::uint16_t>& outFlags,
                  std::vector<std::uint16_t>& outBg,
                  std::unordered_map<int, BotTileExtraInfo>& outExtras,
                  std::vector<BotDrop>& outDrops, std::string& outName, std::uint32_t& outLastDropUid)
{
    outLastDropUid = 0;
    const std::uint8_t* data = extra.data();
    std::size_t len = extra.size();
    if (!data || len < 32) return false;
    std::size_t o = 0;
    std::uint16_t version = 0;
    std::memcpy(&version, data + o, 2); o += 2;
    o += 4;
    if (o + 2 > len) return false;
    std::uint16_t nameLen = 0;
    std::memcpy(&nameLen, data + o, 2); o += 2;
    if (o + nameLen > len) return false;
    outName.assign(reinterpret_cast<const char*>(data + o), nameLen);
    o += nameLen;
    if (o + 12 > len) return false;
    std::uint32_t width = 0, height = 0, count = 0;
    std::memcpy(&width, data + o, 4);
    std::memcpy(&height, data + o + 4, 4);
    std::memcpy(&count, data + o + 8, 4);
    o += 12;
    if (o + 5 > len) return false;
    o += 5;
    if (width == 0 || height == 0 || width > 1000 || height > 1000) return false;
    if (count == 0 || count > 100000 || count > width * height) return false;
    outW = (int)width;
    outH = (int)height;
    outVersion = (int)version;
    outTiles.assign(count, 0);
    outFlags.assign(count, 0);
    outBg.assign(count, 0);
    outExtras.clear();
    for (std::uint32_t idx = 0; idx < count; ++idx) {
        if (o + 8 > len) return false;
        std::uint16_t fg = 0, bg = 0, parent = 0, flag = 0;
        std::memcpy(&fg, data + o, 2);
        std::memcpy(&bg, data + o + 2, 2);
        std::memcpy(&parent, data + o + 4, 2);
        std::memcpy(&flag, data + o + 6, 2);
        o += 8;
        outTiles[idx] = fg;
        outFlags[idx] = flag;
        outBg[idx] = bg;
        if (flag & 0x02) {
            if (o + 2 > len) return false;
            o += 2;
        }
        if ((flag & 0x01) || TileNeedsExtra(fg)) {
            BotTileExtraInfo info{};
            if (!ParseTileExtraInfo(data, len, o, fg, version, info)) return false;
            bool ready = info.type == 4 && info.ready;
            outFlags[idx] = static_cast<std::uint16_t>(ready ? (flag | 0x40) : (flag & ~0x40));
            outExtras[static_cast<int>(idx)] = std::move(info);
        }
        (void)parent;
    }
    outDrops.clear();
    if (o + 12 <= len) {
        o += 12;
        if (o + 8 <= len) {
            std::uint32_t objCount = 0, dropId = 0;
            std::memcpy(&objCount, data + o, 4); o += 4;
            std::memcpy(&dropId, data + o, 4); o += 4;
            outLastDropUid = dropId;
            if (objCount <= 10000) {
                for (std::uint32_t i = 0; i < objCount; ++i) {
                    if (o + 16 > len) break;
                    BotDrop d{};
                    std::uint16_t itemId = 0; float fx = 0.0f, fy = 0.0f; std::uint8_t amount = 0; std::uint32_t objId = 0;
                    std::memcpy(&itemId, data + o, 2);
                    std::memcpy(&fx, data + o + 2, 4);
                    std::memcpy(&fy, data + o + 6, 4);
                    amount = data[o + 10];
                    std::memcpy(&objId, data + o + 12, 4);
                    d.netId = objId;
                    d.itemId = itemId;
                    d.px = fx; d.py = fy;
                    d.x = (int)(fx / 32.0f); d.y = (int)(fy / 32.0f);
                    d.hasPos = fx >= 0.0f && fy >= 0.0f;
                    d.amount = amount > 0 ? amount : 1;
                    outDrops.push_back(d);
                    o += 16;
                }
            }
            (void)dropId;
        }
    }
    return true;
}

std::vector<std::string> SplitPipeValues(const std::string& value)
{
    std::vector<std::string> out;
    std::size_t start = 0;
    while (true) {
        std::size_t bar = value.find('|', start);
        if (bar == std::string::npos) { out.push_back(value.substr(start)); break; }
        out.push_back(value.substr(start, bar - start));
        start = bar + 1;
    }
    return out;
}

float PipeFloatAt(const std::unordered_map<std::string, std::string>& fields, const char* key, int index, float def = 0.0f)
{
    auto it = fields.find(key);
    if (it == fields.end()) return def;
    auto parts = SplitPipeValues(it->second);
    if (index < 0 || index >= (int)parts.size()) return def;
    return std::strtof(parts[(std::size_t)index].c_str(), nullptr);
}

long long PipeIntAt(const std::unordered_map<std::string, std::string>& fields, const char* key, int index, long long def = 0)
{
    auto it = fields.find(key);
    if (it == fields.end()) return def;
    auto parts = SplitPipeValues(it->second);
    if (index < 0 || index >= (int)parts.size()) return def;
    return std::strtoll(parts[(std::size_t)index].c_str(), nullptr, 10);
}

std::string ExtractNumberAfter(const std::string& lowerText, const char* marker)
{
    std::size_t pos = lowerText.find(marker);
    if (pos == std::string::npos) return std::string();
    pos += std::strlen(marker);
    while (pos < lowerText.size()) {
        unsigned char c = static_cast<unsigned char>(lowerText[pos]);
        if (std::isdigit(c) || c == '.') break;
        ++pos;
    }
    std::string out;
    while (pos < lowerText.size()) {
        unsigned char c = static_cast<unsigned char>(lowerText[pos]);
        if (std::isdigit(c) || c == '.') {
            out.push_back(static_cast<char>(c));
            ++pos;
        } else {
            break;
        }
    }
    // Trim trailing dots (e.g. "29.78." at sentence end).
    while (!out.empty() && out.back() == '.') out.pop_back();
    return out;
}

std::string ParsePlaytimeFromDialog(const std::string& markup)
{
    std::string low = Lower(markup);
    std::string hours = ExtractNumberAfter(low, "total time played is");
    std::string days = ExtractNumberAfter(low, "account was created");
    if (hours.empty() && days.empty()) return std::string();
    std::string out;
    if (!hours.empty()) out += hours + " Hours";
    if (!days.empty()) {
        if (!out.empty()) out += " / ";
        out += days + " Days Ago";
    }
    return out;
}

int ParseLevelFromDialog(const std::string& markup)
{
    std::size_t pos = 0;
    while (pos <= markup.size()) {
        std::size_t end = markup.find('\n', pos);
        if (end == std::string::npos) end = markup.size();
        std::string line = markup.substr(pos, end - pos);
        if (line.rfind("add_player_info|", 0) == 0) {
            auto parts = SplitPipeValues(line);
            if (parts.size() > 2) {
                std::string lv = Trim(parts[2]);
                if (!lv.empty() && lv.size() <= 5 &&
                    std::all_of(lv.begin(), lv.end(), [](unsigned char c) { return std::isdigit(c); })) {
                    return std::stoi(lv);
                }
            }
        }
        if (end == markup.size()) break;
        pos = end + 1;
    }
    return 0;
}
bool RunConnectedChain(const LoginResult& login, BotRuntime& runtime, const std::string& initialWorld,
                       const std::string& proxy) {
    std::string connectHost = login.server.server;
    std::uint16_t connectPort = 0;
    if (!ParsePort(login.server.port, connectPort)) {
        runtime.Log("Invalid login server port: " + login.server.port);
        return false;
    }

    std::optional<RedirectInfo> redirect;
    std::string cachedToken;
    std::string cachedUuid;
    std::string worldName;
    {
        std::size_t bar = initialWorld.find(':');
        if (bar == std::string::npos) bar = initialWorld.find('|');
        if (bar != std::string::npos) {
            std::string w = NormalizeWorldName(initialWorld.substr(0, bar));
            std::string id = Trim(initialWorld.substr(bar + 1));
            worldName = id.empty() ? w : (w + "|" + id);
        } else {
            worldName = NormalizeWorldName(initialWorld);
        }
    }
    auto isExitWorldName = [](const std::string& value) -> bool {
        std::string t = Trim(value);
        if (t.empty()) return true;
        std::size_t bar = t.find(':');
        if (bar == std::string::npos) bar = t.find('|');
        if (bar != std::string::npos) t = t.substr(0, bar);
        return NormalizeWorldName(t) == "EXIT";
    };
    const auto chainStart = Clock::now();

    struct BfIdState {
        bool initialized = false;
        std::string key;
        std::vector<std::string> tokens;
        std::size_t index = 0;
        bool awaiting = false;
        std::string currentId;
        int startX = 0, startY = 0;
        bool hasStart = false;
        Clock::time_point nextAttempt{};
        Clock::time_point deadline{};
        int attempts = 0;
        int found = 0;
        std::string lastFound;
        bool done = false;
        bool redirectSeen = false;
    };
    BfIdState bf;
    bool bfActive = false;
    bool invSynced = false;
    auto setModuleStatus = [&](const std::string& s) {
        std::lock_guard<std::mutex> lk(runtime.mu);
        runtime.moduleStatus = s;
    };
    auto bfSetRuntime = [&](const std::string& status, int attempts, int found, const std::string& lastFound) {
        std::lock_guard<std::mutex> lk(runtime.mu);
        runtime.bfStatus = status;
        runtime.bfAttempts = attempts;
        runtime.bfFound = found;
        if (!lastFound.empty()) runtime.bfLastFound = lastFound;
    };


    for (int leg = 0; leg < 6 && !runtime.stopRequested.load(); ++leg) {
        runtime.manualWarp.store(false);
        EnetClient client;
        std::string proxyError;
        if (!client.Create(proxy, &proxyError)) {
            runtime.Log("ENet host create failed" +
                        (proxyError.empty() ? std::string() : ": " + proxyError));
            if (!Trim(proxy).empty()) runtime.SetStatus("Proxy Error");
            return false;
        }
        ENetPeer* peer = nullptr;
        if (!client.Connect(connectHost, connectPort, peer)) {
            runtime.Log("ENet connect failed: " + connectHost + ":" + std::to_string(connectPort));
            return false;
        }

        bool switched = false;
        bool loginRejected = false;
        bool modDisconnect = false;
        bool enterGameSent = false;
        bool inWorld = false;
        bool joinRequested = false;
        bool worldMenuSeen = false;
        std::uint32_t selfNetId = 0;
        std::uint32_t hackType = 0;
        std::uint8_t buildLength = 0;
        std::uint8_t punchLength = 0;
        float velocity = 0.0f;
        float gravity = 0.0f;
        Clock::time_point lastJoin{};
        Clock::time_point lastPingUpdate{};
        std::string lastServerText;
        int worldW = 0, worldH = 0, worldVersion = 0;
        std::vector<std::uint16_t> tiles;
        std::vector<std::uint16_t> tileFlags;
        std::vector<std::uint16_t> tileBg;
        std::unordered_map<int, BotTileExtraInfo> tileExtras;
        std::map<int, int> inventoryCounts;
        std::unordered_set<int> inventoryActive;
        {
            std::lock_guard<std::mutex> lk(runtime.mu);
            inventoryCounts = runtime.inventory;
            inventoryActive = runtime.inventoryActive;
        }
        std::vector<BotDrop> drops;
        std::uint32_t dropIdCounter = 0;
        int localTileX = 0, localTileY = 0;
        float posPx = 0.0f, posPy = 0.0f;
        bool hasPos = false;
        bool rotPosFresh = true;
        bool farmHave[25] = {};
        int farmX[25] = {};
        int farmY[25] = {};
        int farmHits[25] = {};
        std::uint64_t farmNext[25] = {};
        std::uint64_t farmLastActionMs = 0;
        std::uint64_t farmPauseUntilMs = 0;
        bool pnbPrevOn = false;
        int pnbTripState = 0;
        std::uint64_t pnbTripNext = 0;
        std::uint64_t pnbTripStarted = 0;
        std::string pnbReturnWorld;
        int farmActionStreak = 0;
        std::uint64_t lastCollectMs = 0;
        std::uint64_t lastCollectDiagMs = 0;
        std::uint64_t spamNextMs = 0;
        int spamIndex = 0;
        enum class RotState { Init, Warp, Sync, CheckBp, PutBreak, Plant, Harvest, Recovery, Idle };
        enum class RotAction { None, Move, PlaceBlock, BreakBlock, PlantSeed, HarvestTree };
        enum class RotActStatus { Idle, Pending, Confirmed, Failed, Timeout };
        enum class ExtMode { None, Plant, Harvest };
        enum class ExtState { Init, Warp, Sync, Work, Storage, Drop, Wait };
        RotState rotState = RotState::Init;
        RotAction rotAction = RotAction::None;
        RotActStatus rotActStatus = RotActStatus::Idle;
        int rotActionItem = 0;
        int rotActionAttempts = 0;
        std::uint64_t rotActionAt = 0;
        std::uint64_t rotActionDeadline = 0;
        std::uint64_t rotGen = 0;
        std::uint64_t rotActionGen = 0;
        std::uint64_t rotStateAt = 0;
        std::uint64_t rotNextAt = 0;
        std::uint64_t rotBreakAfterPlaceAt = 0;
        int rotBreakHits = 0;
        std::uint64_t rotBreakNextHitAt = 0;
        std::uint64_t rotLastIdleLog = 0;
        std::uint64_t rotPendingSince = 0;
        int rotTargetX = -1, rotTargetY = -1;
        int rotStandX = -1, rotStandY = -1;
        int rotTx = -1, rotTy = -1;
        int rotWarpTries = 0;
        bool rotEnabledPrev = false;
        bool rotPausedForGeiger = false;
        bool rotMapPending = false;
        ExtMode extMode = ExtMode::None;
        ExtState extState = ExtState::Init;
        ExtState extAfterWarp = ExtState::Work;
        bool extMapPending = false;
        std::uint64_t extStateAt = 0;
        std::uint64_t extNextAt = 0;
        std::uint64_t extLastLog = 0;
        std::uint64_t extDropSentAt = 0;
        int extDropItem = 0;
        int extDropTries = 0;
        int extDropGuardSteps = 0;
        bool extDropSent = false;
        std::uint64_t extRestockAt = 0;
        bool extSeedTaken = false;
        std::string extWarpTarget;
        std::string extWarpNorm;
        std::string extCfgFarm;
        std::string extCfgStorage;
        int extCfgSeed = -1;
        std::vector<std::string> extWorldTargets;
        std::vector<int> extWorldSeeds;
        std::size_t extWorldIdx = 0;
        std::string extWorldsRaw;
        bool extDone = false;
        enum class GeigerPhase { Decide, MoveProbe, SettleProbe, MeasureProbe };
        GeigerPhase gPhase = GeigerPhase::Decide;
        bool gPrevOn = false;
        bool gMapPending = false;
        bool gSigValid = false;
        int gSigX = 0, gSigY = 0, gSigArea = 0;
        std::uint64_t gSigTs = 0;
        bool gGreenValid = false;
        int gGreenX = 0, gGreenY = 0, gGreenCount = 0;
        std::uint64_t gGreenAt = 0;
        bool gWorn = false;
        bool gWearPending = false;
        std::uint64_t gWearAt = 0;
        GeigerSearchState gSearch;
        std::uint64_t gLastSignalTs = 0;
        std::map<int, int> gBaseInv;
        int gBaseCharged = 0, gBaseDead = 0;
        std::uint64_t gRechargeUntil = 0;
        bool gPendingDeposit = false;
        std::string gLastWorld;
        std::string gHuntRaw, gDepotRaw, gPickupRaw, gDropIdsRaw;
        std::vector<std::string> gHuntWorlds, gDepotWorlds, gPickupWorlds;
        std::size_t gHuntOffset = 0;
        std::unordered_set<int> gPrizeIds;
        bool gPrizeBuilt = false;
        std::uint64_t gLogNextAt = 0;
        bool gWarpSent = false;
        std::string gWarpTargetNorm;
        std::uint64_t gWarpSince = 0;
        int gWarpTries = 0;
        std::uint64_t gWarpRetryAt = 0;
        GeigerPoint gProbeTarget;
        bool gMoveActive = false;
        std::uint64_t gMoveUntil = 0;
        std::uint64_t gSettleUntil = 0;
        bool gMeasureClose = false;
        std::uint64_t gMeasureBaseline = 0, gMeasureDeadline = 0;
        bool gMeasureHasObs = false;
        GeigerObs gMeasureObs;
        std::uint64_t gRejoinWaitUntil = 0;
        std::uint64_t gPickupEnteredAt = 0;
        std::uint64_t gPickupNextScan = 0;
        int gPickupEmptyScans = 0;
        std::size_t gPickupOffset = 0;
        std::uint64_t gPickupRetryAfter = 0;
        bool gPickupWaiting = false;
        std::uint64_t gPickupSentAt = 0;
        int gPickupTotalBefore = 0;
        std::unordered_set<std::uint32_t> gPickupSkip;
        std::vector<int> gDropQueue;
        int gDropItem = 0;
        bool gDropSent = false;
        std::uint64_t gDropSentAt = 0;
        int gDropTries = 0;
        int gDropBefore = 0;
        std::uint64_t gDropNextAt = 0;
        enum class GhostPhase { Idle, Move, MoveWait, PunchBefore, PlaceWait, PunchAfter };
        GhostPhase hPhase = GhostPhase::Idle;
        bool hPrevOn = false;
        bool hMapPending = false;
        int hNpcId = 0;
        int npcPktLogs = 0;
        int hTargetX = 0, hTargetY = 0;
        std::uint64_t hNextAt = 0;
        bool hMoveActive = false;
        std::uint64_t hMoveUntil = 0;
        int hRewardBefore = 0;
        std::uint64_t hPunchStartAt = 0;
        std::string hLastWorld;
        std::string hNpcSig;
        std::size_t hWorldIdx = 0;
        std::uint64_t hNoNpcSince = 0;
        std::unordered_map<int, std::uint64_t> hDone;
        bool hStoring = false;
        bool hTakingJar = false;
        std::uint64_t hJarSince = 0;
        bool hWarpSent = false;
        std::string hWarpTargetNorm;
        std::uint64_t hWarpSince = 0;
        int hWarpTries = 0;
        std::uint64_t hWarpRetryAt = 0;
        std::uint64_t hStorageWarnAt = 0;
        std::vector<std::pair<int, int>> hDropQueue;
        int hDropItem = 0, hDropWant = 0, hDropBefore = 0, hDropTries = 0;
        bool hDropAll = true, hDropSent = false;
        std::uint64_t hDropSentAt = 0, hDropNextAt = 0;
        std::string rotPendingWorld;
        std::string rotPendingId;
        std::unordered_map<int, std::uint64_t> rotSkipUntil;
        std::uint64_t autoLeaveNextMs = 0;
        int playtimeWrenchTries = 0;
        std::uint64_t playtimeWrenchNextMs = 0;
        bool mvMoving = false;
        int mvSteps = 0;
        std::uint64_t mvNextMs = 0;
        std::deque<std::pair<int, int>> mvRoute;
        std::uint64_t dropBlockedAt = 0;
        int extFuelMask = 0;
        std::uint64_t extFuelAt = 0;
        enum class MvPhase { Init, Warp, Sync, Collect, Drop, Done };
        MvPhase mvPhase = MvPhase::Init;
        MvPhase mvAfterSync = MvPhase::Collect;
        std::string mvCfgKey;
        std::string mvWarpTarget;
        std::string mvWarpNorm;
        std::uint64_t mvPhaseAt = 0;
        std::uint64_t mvNextAt = 0;
        std::uint64_t mvLastLog = 0;
        std::uint64_t mvNoDropSince = 0;
        std::uint64_t mvDropSentAt = 0;
        int mvDropTries = 0;
        int mvGuardSteps = 0;
        int mvWarpTries = 0;
        bool mvDropSent = false;
        bool mvVendUnavailable = false;
        bool mvRestockSent = false;
        std::uint64_t mvRestockSentAt = 0;
        int mvRestockLastX = -1;
        int mvRestockLastY = -1;
        std::vector<std::pair<int, int>> mvRestockTried;
        std::uint64_t mvRestockRetryAt = 0;
        int mvGoalX = -1;
        int mvGoalY = -1;
        std::unordered_map<std::uint32_t, std::uint64_t> mvSkipDrop;
        std::uint32_t mvCollectNetId = 0;
        std::uint64_t mvCollectSince = 0;
        struct PendingPlace {
            int x = 0;
            int y = 0;
            int itemId = 0;
            std::uint64_t deadline = 0;
        };
        std::vector<PendingPlace> pendingPlaces;
        struct PendingCollect {
            int itemId = 0;
            int amount = 0;
            std::uint64_t deadline = 0;
        };
        std::unordered_map<std::uint32_t, PendingCollect> pendingCollected;
        auto nowMs = []() -> std::uint64_t {
            return static_cast<std::uint64_t>(
                std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count());
        };
        auto noteLoginRejected = [&](const std::string& message) {
            std::string low = Lower(message);
            bool suspended = low.find("suspended") != std::string::npos || low.find("banned") != std::string::npos;
            if (!suspended && low.find("fail to login") == std::string::npos &&
                low.find("too many") == std::string::npos &&
                low.find("maintenance") == std::string::npos &&
                low.find("update required") == std::string::npos) {
                return;
            }
            std::string clean;
            for (std::size_t i = 0; i < message.size(); ++i) {
                if (message[i] == '`') { ++i; continue; }
                clean.push_back(message[i]);
            }
            const std::string prefix = "action|log msg|";
            if (clean.rfind(prefix, 0) == 0) clean.erase(0, prefix.size());
            {
                std::string lowClean = Lower(clean);
                std::size_t ap = lowClean.find("account (");
                if (ap != std::string::npos) {
                    std::size_t st = ap + 9;
                    std::size_t en = clean.find(')', st);
                    if (en != std::string::npos && en > st) {
                        std::string acc = Trim(clean.substr(st, en - st));
                        if (!acc.empty()) {
                            std::lock_guard<std::mutex> lk(runtime.mu);
                            runtime.accountName = acc;
                            if (runtime.growId.empty()) runtime.growId = acc;
                        }
                    }
                }
            }
            runtime.SetError(clean.empty() ? message : clean);
            runtime.SetStatus(suspended ? "Account suspended (banned)" : "Login rejected");
            runtime.Log(suspended ? "Login rejected: account suspended/banned" : "Login rejected by server");
            {
                std::lock_guard<std::mutex> lk(runtime.mu);
                runtime.loginRejected = true;
            }
            loginRejected = true;
        };
        auto dbgMaskNow = [&]() -> int {
            std::lock_guard<std::mutex> lk(runtime.mu);
            return runtime.automation.debugMask;
        };
        auto dbgWrite = [&](int bit, const std::string& line) {
            if (dbgMaskNow() & (1 << bit)) runtime.DebugLog(true, line);
        };
        auto fmtVariants = [](const VariantList& vl) -> std::string {
            std::string s;
            for (int i = 0; i < 16; ++i) {
                const Variant* v = vl.Get(i);
                if (!v) break;
                if (!s.empty()) s += " | ";
                switch (v->type) {
                    case Variant::Type::String: s += v->s; break;
                    case Variant::Type::Float: {
                        char b[48]; std::snprintf(b, sizeof(b), "%.2f", v->f); s += b; break;
                    }
                    case Variant::Type::Signed: s += std::to_string(v->i); break;
                    case Variant::Type::Unsigned: s += std::to_string(v->u); break;
                    case Variant::Type::Vec2: {
                        char b[64]; std::snprintf(b, sizeof(b), "(%.1f,%.1f)", v->v2.x, v->v2.y); s += b; break;
                    }
                    case Variant::Type::Vec3: {
                        char b[80]; std::snprintf(b, sizeof(b), "(%.1f,%.1f,%.1f)", v->v2.x, v->v2.y, v->vz); s += b; break;
                    }
                    default: s += "?"; break;
                }
            }
            return s;
        };
        auto sendGame = [&](const GameUpdatePacket& gp) {
            if (peer) {
                if (gp.packetType == static_cast<std::uint8_t>(GamePacketType::TileChangeRequest) &&
                    gp.value > 0 && gp.value != 18 && gp.value != 32 &&
                    gp.intX >= 0 && gp.intY >= 0 && gp.intX < worldW && gp.intY < worldH) {
                    pendingPlaces.erase(std::remove_if(pendingPlaces.begin(), pendingPlaces.end(),
                        [&](const PendingPlace& p) { return p.x == gp.intX && p.y == gp.intY; }),
                        pendingPlaces.end());
                    PendingPlace pp;
                    pp.x = gp.intX;
                    pp.y = gp.intY;
                    pp.itemId = static_cast<int>(gp.value);
                    pp.deadline = nowMs() + 5000;
                    pendingPlaces.push_back(pp);
                }
                client.Send(peer, MakeGamePacket(gp), true);
                EmitLuaRaw(runtime, false, gp);
                if (dbgMaskNow() & 1) {
                    char b[256];
                    std::snprintf(b, sizeof(b), "[C] GP type=%u netId=%u target=%u intX=%d intY=%d fX=%.1f fY=%.1f val=%u len=%zu",
                                  (unsigned)gp.packetType, (unsigned)gp.netId, (unsigned)gp.targetNetId,
                                  (int)gp.intX, (int)gp.intY, gp.vectorX, gp.vectorY, (unsigned)gp.value,
                                  gp.extraData.size());
                    runtime.DebugLog(true, b);
                }
            }
        };
        auto storeRuntimePos = [&]() {
            std::lock_guard<std::mutex> lk(runtime.mu);
            runtime.selfNetId = selfNetId;
            runtime.localTileX = localTileX;
            runtime.localTileY = localTileY;
            runtime.posX = posPx;
            runtime.posY = posPy;
            runtime.hasPos = hasPos;
            runtime.worldWidth = worldW;
            runtime.worldHeight = worldH;
            runtime.worldVersion = worldVersion;
        };
        auto getLocalTileId = [&](int x, int y) -> int {
            if (x < 0 || y < 0 || x >= worldW || y >= worldH) return 0;
            std::size_t idx = static_cast<std::size_t>(y) * static_cast<std::size_t>(worldW) + static_cast<std::size_t>(x);
            if (idx >= tiles.size()) return 0;
            return tiles[idx];
        };
        auto setLocalTileId = [&](int x, int y, int id) {
            if (x < 0 || y < 0 || x >= worldW || y >= worldH) return;
            std::size_t idx = static_cast<std::size_t>(y) * static_cast<std::size_t>(worldW) + static_cast<std::size_t>(x);
            if (idx >= tiles.size()) return;
            tiles[idx] = static_cast<std::uint16_t>(id);
            std::lock_guard<std::mutex> lk(runtime.mu);
            if (idx < runtime.tiles.size()) runtime.tiles[idx] = static_cast<std::uint16_t>(id);
        };
        auto getLocalTileFlag = [&](int x, int y) -> int {
            if (x < 0 || y < 0 || x >= worldW || y >= worldH) return 0;
            std::size_t idx = static_cast<std::size_t>(y) * static_cast<std::size_t>(worldW) + static_cast<std::size_t>(x);
            if (idx >= tileFlags.size()) return 0;
            return tileFlags[idx];
        };
        auto setLocalTileState = [&](int x, int y, int fg, int flag) {
            if (x < 0 || y < 0 || x >= worldW || y >= worldH) return;
            std::size_t idx = static_cast<std::size_t>(y) * static_cast<std::size_t>(worldW) + static_cast<std::size_t>(x);
            if (idx >= tiles.size()) return;
            tiles[idx] = static_cast<std::uint16_t>(fg);
            if (idx < tileFlags.size()) tileFlags[idx] = static_cast<std::uint16_t>(flag);
            std::lock_guard<std::mutex> lk(runtime.mu);
            if (idx < runtime.tiles.size()) runtime.tiles[idx] = static_cast<std::uint16_t>(fg);
            if (idx < runtime.tileFlags.size()) runtime.tileFlags[idx] = static_cast<std::uint16_t>(flag);
        };
        auto setLocalTileBg = [&](int x, int y, int bg) {
            if (x < 0 || y < 0 || x >= worldW || y >= worldH) return;
            std::size_t idx = static_cast<std::size_t>(y) * static_cast<std::size_t>(worldW) + static_cast<std::size_t>(x);
            if (idx < tileBg.size()) tileBg[idx] = static_cast<std::uint16_t>(bg);
            std::lock_guard<std::mutex> lk(runtime.mu);
            if (idx < runtime.tileBg.size()) runtime.tileBg[idx] = static_cast<std::uint16_t>(bg);
        };
        auto invCount = [&](int id) -> int {
            auto it = inventoryCounts.find(id);
            return it == inventoryCounts.end() ? 0 : it->second;
        };
        auto itemStackCap = [](int id) -> int {
            di::ItemInfoFull fi{};
            if (di::ItemDbInfo(static_cast<uint32_t>(id), &fi) && fi.MaxAmount > 0) return fi.MaxAmount;
            return 200;
        };
        auto syncInventory = [&]() {
            std::lock_guard<std::mutex> lk(runtime.mu);
            runtime.inventory = inventoryCounts;
            runtime.inventoryActive = inventoryActive;
        };
        auto syncDrops = [&]() {
            std::vector<BotDropInfo> infos;
            infos.reserve(drops.size());
            for (const auto& d : drops) {
                BotDropInfo info;
                info.netId = d.netId;
                info.itemId = d.itemId;
                info.x = d.x;
                info.y = d.y;
                info.px = d.px;
                info.py = d.py;
                info.hasPos = d.hasPos;
                info.amount = d.amount;
                infos.push_back(std::move(info));
            }
            std::lock_guard<std::mutex> lk(runtime.mu);
            runtime.drops = std::move(infos);
        };
        auto confirmPlace = [&](int tx, int ty, int fg, int bg) {
            for (auto it = pendingPlaces.begin(); it != pendingPlaces.end(); ++it) {
                if (it->x != tx || it->y != ty) continue;
                int iid = it->itemId;
                bool accepted = (fg == iid) || (bg == iid);
                pendingPlaces.erase(it);
                int before = invCount(iid);
                if (accepted) {
                    int cur = before;
                    if (cur > 0) {
                        int next = cur - 1;
                        if (next <= 0) inventoryCounts.erase(iid);
                        else inventoryCounts[iid] = next;
                        syncInventory();
                    }
                }
                runtime.DebugLog(true, "[INV] Place(" + std::to_string(tx) + "," + std::to_string(ty) +
                                       ") item=" + std::to_string(iid) + " fg=" + std::to_string(fg) +
                                       " bg=" + std::to_string(bg) + " accepted=" + (accepted ? "1" : "0") +
                                       " " + std::to_string(before) + "->" + std::to_string(invCount(iid)));
                return;
            }
        };
        auto applyTileBytes = [&](int tx, int ty, const std::uint8_t* data, std::size_t len, bool hasFlags) {
            if (worldW <= 0 || worldH <= 0 || tx < 0 || ty < 0 || tx >= worldW || ty >= worldH || len < 2) return;
            int prevFg = getLocalTileId(tx, ty);
            std::uint16_t fg = 0, bg = 0, flag = 0;
            std::memcpy(&fg, data, 2);
            if (len >= 4) std::memcpy(&bg, data + 2, 2);
            BotTileExtraInfo info{};
            bool hasInfo = false;
            if (hasFlags) {
                if (len >= 8) {
                    std::memcpy(&flag, data + 6, 2);
                    if (flag & 0x0001) {
                        std::size_t eo = 8;
                        if (flag & 0x0002) eo += 2;
                        hasInfo = ParseTileExtraInfo(data, len, eo, fg,
                                                     static_cast<std::uint16_t>(worldVersion), info);
                    }
                    if (hasInfo && info.type == 4 && info.ready) flag |= 0x40;
                    else flag &= static_cast<std::uint16_t>(~0x40);
                } else {
                    flag = static_cast<std::uint16_t>(getLocalTileFlag(tx, ty)) &
                           static_cast<std::uint16_t>(~0x40);
                }
            } else {
                flag = static_cast<std::uint16_t>(getLocalTileFlag(tx, ty));
                if (fg == 0 || prevFg != (int)fg) flag = 0;
            }
            if (len >= 4) setLocalTileBg(tx, ty, bg);
            setLocalTileState(tx, ty, fg, flag);
            confirmPlace(tx, ty, fg, bg);
            int idx = ty * worldW + tx;
            if (hasInfo) {
                tileExtras[idx] = info;
                std::lock_guard<std::mutex> lk(runtime.mu);
                runtime.tileExtras[idx] = info;
            } else if (hasFlags || fg == 0 || prevFg != (int)fg) {
                tileExtras.erase(idx);
                std::lock_guard<std::mutex> lk(runtime.mu);
                runtime.tileExtras.erase(idx);
            }
        };
        // Rotation movement: path finder ported from Deepinternal (game.cpp
        // FindTilePath / FindTileRoute / PathFindDestination). Routes are computed
        // with A*, then walked one tile per State packet (same as the real client).
        std::deque<std::pair<int, int>> rotTpQueue;
        std::uint64_t rotTpNextMs = 0;
        auto rotSendStateStep = [&](int nx, int ny, bool facingLeft) {
            localTileX = nx;
            localTileY = ny;
            posPx = static_cast<float>(nx) * 32.0f;
            posPy = static_cast<float>(ny) * 32.0f;
            hasPos = true;
            rotPosFresh = true;
            GameUpdatePacket st{};
            st.packetType = static_cast<std::uint8_t>(GamePacketType::State);
            st.netId = selfNetId != 0 ? selfNetId : 0xFFFFFFFFu;
            st.flags = 0x00000001u | 0x00000020u;  // WALK | STANDING
            if (facingLeft) st.flags |= 0x00000010u;  // FACING_LEFT
            st.vectorX = posPx;
            st.vectorY = posPy + 2.0f;
            st.vectorX2 = 0.0f;
            st.vectorY2 = 0.0f;
            st.intX = -1;
            st.intY = -1;
            if (peer) client.Send(peer, MakeGamePacket(st), false);
            EmitLuaRaw(runtime, false, st);
            storeRuntimePos();
        };
        auto rotGuardStep = [&](bool horizontal) -> bool {
            if (!hasPos || worldW <= 0 || worldH <= 0 || tiles.empty()) return false;
            int dx = horizontal ? 1 : 0;
            int dy = horizontal ? 0 : 1;
            auto walkable = [&](int x, int y) -> bool {
                return x >= 0 && y >= 0 && x < worldW && y < worldH &&
                       !IsSolidItemId(getLocalTileId(x, y));
            };
            int nx = localTileX + dx;
            int ny = localTileY + dy;
            if (!walkable(nx, ny)) {
                nx = localTileX - dx;
                ny = localTileY - dy;
                if (!walkable(nx, ny)) return false;
            }
            rotSendStateStep(nx, ny, nx < localTileX);
            return true;
        };
        // Ported from Deepinternal game.cpp: FindTilePath (BFS). Returns the full path
        // from the first step to the goal tile; the goal is allowed even when solid.
        auto rotFindTilePath = [&](int tx, int ty, std::vector<int>& pathOut) -> bool {
            pathOut.clear();
            if (worldW <= 0 || worldH <= 0) return false;
            int sx = localTileX, sy = localTileY;
            if (sx < 0 || sy < 0 || sx >= worldW || sy >= worldH) return false;
            if (tx < 0 || ty < 0 || tx >= worldW || ty >= worldH) return false;
            if (sx == tx && sy == ty) return true;
            size_t total = static_cast<size_t>(worldW) * static_cast<size_t>(worldH);
            if (total == 0 || total > 25000000ULL) return false;
            int start = sy * worldW + sx;
            int goal = ty * worldW + tx;
            std::vector<int32_t> prev(total, -2);
            prev[start] = -1;
            std::deque<int> q;
            q.push_back(start);
            static const int DX[4] = { 1, -1, 0, 0 };
            static const int DY[4] = { 0, 0, 1, -1 };
            bool found = false;
            while (!q.empty()) {
                int cur = q.front();
                q.pop_front();
                int cx = cur % worldW;
                int cy = cur / worldW;
                for (int d = 0; d < 4; ++d) {
                    int nx = cx + DX[d];
                    int ny = cy + DY[d];
                    if (nx < 0 || ny < 0 || nx >= worldW || ny >= worldH) continue;
                    int ni = ny * worldW + nx;
                    if (prev[ni] != -2) continue;
                    if (!(nx == tx && ny == ty) && IsSolidItemId(getLocalTileId(nx, ny))) continue;
                    prev[ni] = cur;
                    if (ni == goal) { found = true; q.clear(); break; }
                    q.push_back(ni);
                }
                if (found) break;
            }
            if (!found) return false;
            std::vector<int> chain;
            for (int cur = goal; cur != -1; cur = prev[cur]) chain.push_back(cur);
            for (int i = static_cast<int>(chain.size()) - 2; i >= 0; --i) pathOut.push_back(chain[i]);
            return true;
        };
        // Ported from Deepinternal game.cpp: PathFindDestination. Destination tile to
        // walk to; moves to the adjacent tile when the target tile itself is solid.
        auto rotFindDestination = [&](int tx, int ty, int& dx, int& dy) -> bool {
            dx = tx;
            dy = ty;
            std::vector<int> path;
            if (!rotFindTilePath(tx, ty, path)) return false;
            if (IsSolidItemId(getLocalTileId(tx, ty))) {
                if (path.size() >= 2) {
                    dx = path[path.size() - 2] % worldW;
                    dy = path[path.size() - 2] / worldW;
                } else {
                    dx = localTileX;
                    dy = localTileY;
                }
            }
            return true;
        };
        // Ported from Deepinternal game.cpp: FindTileRoute (A*). The route ends on the
        // tile before the goal when the goal tile is solid.
        auto rotFindRoute = [&](int tx, int ty, std::vector<std::pair<int, int>>& out) -> bool {
            out.clear();
            if (worldW <= 0 || worldH <= 0) return false;
            int sx = localTileX, sy = localTileY;
            if (sx < 0 || sy < 0 || sx >= worldW || sy >= worldH) return false;
            if (tx < 0 || ty < 0 || tx >= worldW || ty >= worldH) return false;
            if (sx == tx && sy == ty) return true;
            size_t total = static_cast<size_t>(worldW) * static_cast<size_t>(worldH);
            if (total == 0 || total > 25000000ULL) return false;
            auto blocked = [&](int x, int y) { return IsSolidItemId(getLocalTileId(x, y)); };
            struct Node {
                int idx;
                int g;
                int f;
                bool operator>(const Node& o) const { return f > o.f; }
            };
            auto manhattan = [](int x1, int y1, int x2, int y2) {
                return std::abs(x1 - x2) + std::abs(y1 - y2);
            };
            int start = sy * worldW + sx;
            int goal = ty * worldW + tx;
            std::priority_queue<Node, std::vector<Node>, std::greater<Node>> openSet;
            std::vector<int32_t> gScore(total, 0x3FFFFFFF);
            std::vector<int32_t> prev(total, -2);
            gScore[start] = 0;
            prev[start] = -1;
            int h0 = manhattan(sx, sy, tx, ty);
            openSet.push({ start, 0, h0 });
            static const int DX[4] = { 1, -1, 0, 0 };
            static const int DY[4] = { 0, 0, 1, -1 };
            bool found = false;
            while (!openSet.empty()) {
                Node current = openSet.top();
                openSet.pop();
                int cur = current.idx;
                if (cur == goal) { found = true; break; }
                if (current.g > gScore[cur]) continue;
                int cx = cur % worldW;
                int cy = cur / worldW;
                for (int d = 0; d < 4; ++d) {
                    int nx = cx + DX[d];
                    int ny = cy + DY[d];
                    if (nx < 0 || ny < 0 || nx >= worldW || ny >= worldH) continue;
                    int ni = ny * worldW + nx;
                    if (!(nx == tx && ny == ty) && blocked(nx, ny)) continue;
                    int tentativeG = gScore[cur] + 1;
                    if (tentativeG < gScore[ni]) {
                        gScore[ni] = tentativeG;
                        int h = manhattan(nx, ny, tx, ty);
                        prev[ni] = cur;
                        openSet.push({ ni, tentativeG, tentativeG + h });
                    }
                }
            }
            if (!found) return false;
            std::vector<int> chain;
            for (int cur = goal; cur != -1; cur = prev[cur]) chain.push_back(cur);
            for (int i = static_cast<int>(chain.size()) - 1; i >= 0; --i) {
                int x = chain[i] % worldW;
                int y = chain[i] / worldW;
                if (x == sx && y == sy) continue;
                out.push_back({ x, y });
            }
            if (!out.empty() && blocked(tx, ty)) out.pop_back();
            return true;
        };
        // Returns 1 = route queued, 0 = already there, -1 = unreachable. force resends
        // the final state once so a dropped position packet can be confirmed.
        auto rotStartWalk = [&](int tx, int ty, bool force, std::uint64_t now) -> int {
            rotTpQueue.clear();
            if (worldW <= 0 || worldH <= 0 || tx < 0 || ty < 0 || tx >= worldW || ty >= worldH) return -1;
            if (localTileX == tx && localTileY == ty) {
                if (!force) return 0;
                rotTpQueue.push_back({ tx, ty });
                rotTpNextMs = now;
                return 1;
            }
            std::vector<std::pair<int, int>> route;
            if (!rotFindRoute(tx, ty, route)) {
                runtime.Log("Rot: no path to (" + std::to_string(tx) + "," + std::to_string(ty) +
                            ") from (" + std::to_string(localTileX) + "," + std::to_string(localTileY) + ")");
                return -1;
            }
            if (route.empty()) {
                if (!force) return 0;
                rotTpQueue.push_back({ tx, ty });
                rotTpNextMs = now;
                return 1;
            }
            std::pair<int, int> last = route.back();
            for (std::size_t i = 0; i < route.size(); i += 8) {
                if (rotTpQueue.empty() || rotTpQueue.back() != route[i]) rotTpQueue.push_back(route[i]);
            }
            if (rotTpQueue.empty() || rotTpQueue.back() != last) rotTpQueue.push_back(last);
            rotTpNextMs = now;
            runtime.Log("Rot: path (" + std::to_string(localTileX) + "," + std::to_string(localTileY) +
                        ") -> (" + std::to_string(tx) + "," + std::to_string(ty) + ") steps=" +
                        std::to_string(route.size()) + " hops=" + std::to_string(rotTpQueue.size()));
            return 1;
        };
        auto rotPunchAt = [&](int tx, int ty, int value, bool tilePos) {
            GameUpdatePacket tp{};
            tp.packetType = static_cast<std::uint8_t>(GamePacketType::TileChangeRequest);
            tp.netId = 0xFFFFFFFFu;
            tp.value = static_cast<std::uint32_t>(value);
            if (tilePos) {
                tp.vectorX = static_cast<float>(tx) * 32.0f;
                tp.vectorY = static_cast<float>(ty) * 32.0f;
            } else {
                tp.vectorX = posPx;
                tp.vectorY = posPy;
            }
            tp.intX = tx;
            tp.intY = ty;
            sendGame(tp);
        };
        auto rotUseDoor = [&]() {
            GameUpdatePacket ud{};
            ud.packetType = static_cast<std::uint8_t>(GamePacketType::TileActivateRequest);
            ud.netId = 0xFFFFFFFFu;
            ud.value = 0;
            ud.vectorX = posPx;
            ud.vectorY = posPy;
            ud.intX = localTileX;
            ud.intY = localTileY;
            sendGame(ud);
        };
        auto rotSendText = [&](const std::string& text) {
            if (peer) client.Send(peer, MakeTextPacket(text), true);
        };
        auto rotationAutoCollect = [&](const BotAutomationConfig& cfg, const std::vector<int>& cantTake,
                                       std::uint64_t now, bool force, int onlyItem, bool ghost = false) -> bool {
            if ((!force && !ghost && !cfg.autoCollect && !(cfg.harvestEnabled && cfg.harvestOnly)) ||
                !hasPos || drops.empty()) return false;
            int delay = std::clamp(cfg.collectDelayMs, 50, 1000);
            if (now - lastCollectMs < static_cast<std::uint64_t>(delay)) return false;
            lastCollectMs = now;
            std::vector<BotDrop> snap = drops;
            const int R = force ? 5 : std::clamp(cfg.collectRadius, 1, 30);
            float rPx = static_cast<float>(R) * 32.0f;
            float botX = posPx;
            float botY = posPy;
            int sent = 0, inRange = 0;
            float nearestDist = 1e30f;
            for (const auto& d : snap) {
                if (!d.hasPos) continue;
                if (pendingCollected.count(d.netId)) continue;
                if (d.seenAt != 0 && now < d.seenAt + 250) continue;
                if (onlyItem > 0 && d.itemId != onlyItem) continue;
                if (cfg.antiTakeGems && d.itemId == 112) continue;
                if (std::find(cantTake.begin(), cantTake.end(), d.itemId) != cantTake.end()) continue;
                float dx = std::fabs(botX - d.px);
                float dy = std::fabs(botY - d.py);
                float distTiles = std::max(dx, dy) / 32.0f;
                if (distTiles < nearestDist) nearestDist = distTiles;
                if (dx > rPx || dy > rPx) continue;
                ++inRange;
                GameUpdatePacket cp{};
                cp.packetType = static_cast<std::uint8_t>(GamePacketType::ItemActivateObjectRequest);
                cp.netId = 0xFFFFFFFFu;
                cp.targetNetId = static_cast<std::int32_t>(d.netId);
                cp.value = d.netId;
                cp.vectorX = d.px;
                cp.vectorY = d.py;
                cp.intX = static_cast<int>(d.px / 32.0f);
                cp.intY = static_cast<int>(d.py / 32.0f);
                sendGame(cp);
                pendingCollected[d.netId] = { d.itemId, d.amount, now + 1000 };
                ++sent;
            }
            if (sent == 0 && now - lastCollectDiagMs >= 2000) lastCollectDiagMs = now;
            return sent > 0;
        };
        auto rotSplitWorld = [](const std::string& value, std::string& world, std::string& id) {
            std::string t = Trim(value);
            world.clear(); id.clear();
            if (t.empty()) return;
            std::size_t bar = t.find(':');
            if (bar == std::string::npos) bar = t.find('|');
            if (bar == std::string::npos) { world = t; return; }
            world = Trim(t.substr(0, bar));
            id = Trim(t.substr(bar + 1));
        };
        auto rotMainName = [](const std::string& value) -> std::string {
            std::size_t bar = value.find(':');
            const std::size_t pipe = value.find('|');
            if (bar == std::string::npos || (pipe != std::string::npos && pipe < bar)) bar = pipe;
            return NormalizeWorldName(bar == std::string::npos ? value : value.substr(0, bar));
        };
        auto rotRequestWarpTo = [&](const std::string& target, const char* tag) -> bool {
            if (target.empty()) return false;
            if (!rotPendingWorld.empty()) return false;
            std::string world, id;
            rotSplitWorld(target, world, id);
            rotPendingWorld = NormalizeWorldName(world);
            rotPendingId = Lower(Trim(id));
            if (rotPendingWorld.empty()) return false;
            rotPendingSince = nowMs();
            std::string request = rotPendingWorld;
            if (!id.empty()) request += "|" + id;
            runtime.RequestWarp(request);
            return true;
        };
        auto rotZigzagScan = [&](auto&& visit) {
            for (int y = 0; y < worldH; ++y) {
                bool reverse = (y & 1) != 0;
                for (int i = 0; i < worldW; ++i) {
                    int x = reverse ? (worldW - 1 - i) : i;
                    if (!visit(x, y)) return;
                }
            }
        };
        auto rotReadyAt = [&](int x, int y, int seedId) -> bool {
            if (getLocalTileId(x, y) != seedId) return false;
            int idx = y * worldW + x;
            auto it = tileExtras.find(idx);
            return it != tileExtras.end() && it->second.type == 4 && it->second.ready;
        };
        auto rotStateName = [](RotState s) -> const char* {
            switch (s) {
                case RotState::Init: return "INITIALIZE";
                case RotState::Warp: return "WARP";
                case RotState::Sync: return "SYNC";
                case RotState::CheckBp: return "CHECK_BP";
                case RotState::PutBreak: return "PUTBREAK";
                case RotState::Plant: return "PLANT";
                case RotState::Harvest: return "HARVEST";
                case RotState::Recovery: return "RECOVERY";
                case RotState::Idle: return "IDLE";
            }
            return "?";
        };
        auto rotActionName = [](RotAction a) -> const char* {
            switch (a) {
                case RotAction::None: return "none";
                case RotAction::Move: return "move";
                case RotAction::PlaceBlock: return "place_block";
                case RotAction::BreakBlock: return "punch";
                case RotAction::PlantSeed: return "plant_seed";
                case RotAction::HarvestTree: return "harvest_tree";
            }
            return "?";
        };
        auto rotResetCycle = [&]() {
            ++rotGen;
            rotState = RotState::Idle;
            rotAction = RotAction::None;
            rotActStatus = RotActStatus::Idle;
            rotActionGen = rotGen;
            rotActionItem = 0;
            rotActionAttempts = 0;
            rotActionAt = 0;
            rotActionDeadline = 0;
            rotStateAt = 0;
            rotNextAt = 0;
            rotBreakAfterPlaceAt = 0;
            rotBreakHits = 0;
            rotBreakNextHitAt = 0;
            rotPendingSince = 0;
            rotTargetX = rotTargetY = rotStandX = rotStandY = rotTx = rotTy = -1;
            rotWarpTries = 0;
            rotPendingWorld.clear();
            rotPendingId.clear();
            rotSkipUntil.clear();
            rotTpQueue.clear();
            rotLastIdleLog = 0;
        };
        auto rotOnMapLoaded = [&]() {
            rotMapPending = true;
            extMapPending = true;
        };
        auto rotationTick = [&](const BotAutomationConfig& cfg, const std::vector<int>& cantTake, std::uint64_t now) {
            const bool extPlant = cfg.plantEnabled && !cfg.bfIdEnabled;
            const bool extHarvest = cfg.harvestEnabled && !cfg.bfIdEnabled && !extPlant;
            const ExtMode reqExt = extPlant ? ExtMode::Plant : (extHarvest ? ExtMode::Harvest : ExtMode::None);
            if ((cfg.geigerEnabled || cfg.ghostEnabled) && !cfg.bfIdEnabled) {
                if (!rotPausedForGeiger) {
                    rotPausedForGeiger = true;
                    rotMapPending = false;
                    extMapPending = false;
                    const char* who = cfg.ghostEnabled ? "Ghost" : "Geiger";
                    if (rotEnabledPrev) {
                        rotEnabledPrev = false;
                        rotResetCycle();
                        runtime.Log(std::string("Rot: paused for ") + who);
                    }
                    if (extMode != ExtMode::None) {
                        extMode = ExtMode::None;
                        extState = ExtState::Init;
                        extRestockAt = 0;
                        extSeedTaken = false;
                        extCfgSeed = -1;
                        extCfgFarm.clear();
                        extCfgStorage.clear();
                        rotResetCycle();
                        setModuleStatus("");
                        runtime.Log(std::string("Ext: paused for ") + who);
                    }
                }
                return;
            }
            rotPausedForGeiger = false;
            if ((!cfg.rotationEnabled && reqExt == ExtMode::None) || cfg.bfIdEnabled) {
                rotMapPending = false;
                extMapPending = false;
                if (rotEnabledPrev) {
                    rotEnabledPrev = false;
                    rotResetCycle();
                    runtime.Log("Rot: disabled");
                }
                if (extMode != ExtMode::None) {
                    extMode = ExtMode::None;
                    extState = ExtState::Init;
                    extRestockAt = 0;
                    extSeedTaken = false;
                    extCfgSeed = -1;
                    extCfgFarm.clear();
                    extCfgStorage.clear();
                    extFuelMask = 0;
                    extFuelAt = 0;
                    rotResetCycle();
                    setModuleStatus("");
                    runtime.Log("Ext: disabled");
                }
                return;
            }
            if (reqExt != ExtMode::None) {
                rotMapPending = false;
                if (rotEnabledPrev) {
                    rotEnabledPrev = false;
                    rotResetCycle();
                    runtime.Log(std::string("Rot: paused for ") +
                                (reqExt == ExtMode::Plant ? "Plant" : "Harvest"));
                }
                if (extMode != reqExt) {
                    extMode = reqExt;
                    extState = ExtState::Init;
                    extAfterWarp = ExtState::Work;
                    extMapPending = false;
                    extDropItem = 0;
                    extDropTries = 0;
                    extDropSent = false;
                    extDropSentAt = 0;
                    extRestockAt = 0;
                    extSeedTaken = false;
                    extStateAt = extNextAt = extLastLog = 0;
                    extWarpTarget.clear();
                    extWarpNorm.clear();
                    extCfgSeed = -1;
                    extCfgFarm.clear();
                    extCfgStorage.clear();
                    rotResetCycle();
                    extDone = false;
                    extWorldIdx = 0;
                    extWorldsRaw.clear();
                    setModuleStatus(reqExt == ExtMode::Plant ? "Planting" : "Harvesting");
                    runtime.Log(std::string(extMode == ExtMode::Plant ? "Plant" : "Harvest") + ": enabled");
                }
            } else {
                extMapPending = false;
                if (extMode != ExtMode::None) {
                    extMode = ExtMode::None;
                    extState = ExtState::Init;
                    extDropItem = 0;
                    extDropTries = 0;
                    extDropSent = false;
                    extDropSentAt = 0;
                    extRestockAt = 0;
                    extSeedTaken = false;
                    extCfgSeed = -1;
                    extCfgFarm.clear();
                    extCfgStorage.clear();
                    extFuelMask = 0;
                    extFuelAt = 0;
                    rotResetCycle();
                    setModuleStatus("");
                    runtime.Log("Ext: disabled");
                }
                if (!rotEnabledPrev) {
                    rotEnabledPrev = true;
                    rotResetCycle();
                    rotMapPending = false;
                    rotState = RotState::Init;
                    rotNextAt = 0;
                    runtime.Log("Rot: enabled");
                }
                if (rotMapPending) {
                    rotMapPending = false;
                    rotResetCycle();
                    if (rotEnabledPrev) {
                        rotState = RotState::Sync;
                        rotStateAt = now;
                        runtime.Log("Rot: map loaded -> SYNC");
                    }
                }
                rotationAutoCollect(cfg, cantTake, now, true, 0);
            }

            if (extMode != ExtMode::None) {
                const bool extPlantCfg = extMode == ExtMode::Plant;
                const std::string curFarm = extPlantCfg ? cfg.plantWorld : cfg.harvestWorld;
                const std::string curStorage = extPlantCfg ? cfg.plantStorageWorld
                                                           : (cfg.harvestOnly ? std::string() : cfg.harvestStorageWorld);
                const int curSeed = std::clamp(extPlantCfg ? cfg.plantSeedId : cfg.harvestTreeId, 1, 50000);
                if (extCfgSeed < 0) {
                    extCfgFarm = curFarm;
                    extCfgStorage = curStorage;
                    extCfgSeed = curSeed;
                } else if (curFarm != extCfgFarm || curStorage != extCfgStorage || curSeed != extCfgSeed) {
                    extCfgFarm = curFarm;
                    extCfgStorage = curStorage;
                    extCfgSeed = curSeed;
                    extState = ExtState::Init;
                    extAfterWarp = ExtState::Work;
                    extDropItem = 0;
                    extDropTries = 0;
                    extDropSent = false;
                    extDropSentAt = 0;
                    extRestockAt = 0;
                    extSeedTaken = false;
                    extMapPending = false;
                    extWarpTarget.clear();
                    extWarpNorm.clear();
                    extStateAt = extNextAt = 0;
                    rotResetCycle();
                    runtime.Log("Ext: config changed, restart");
                }
            }

            const int seedId = std::clamp(cfg.rotationSeedId, 1, 50000);
            const int blockId = std::clamp(cfg.rotationBlockId, 1, 50000);
            const int treeId = seedId;
            const int maxBlock = std::max(0, cfg.rotationMaxBlock);
            auto rotDelay = [](int ms) -> std::uint64_t {
                return static_cast<std::uint64_t>(std::clamp(ms, 250, 1000));
            };
            const std::uint64_t breakDelay = rotDelay(cfg.rotationBreakDelayMs);
            const std::uint64_t placeDelay = rotDelay(cfg.rotationPunchDelayMs);
            const std::uint64_t harvestDelay = rotDelay(cfg.rotationHarvestDelayMs);
            const std::uint64_t plantDelay = rotDelay(cfg.rotationPlantDelayMs);
            const std::uint64_t tileTimeout = std::max<std::uint64_t>(
                1200, std::max(std::max(breakDelay, placeDelay), std::max(harvestDelay, plantDelay)) * 4);
            const std::uint64_t settleDelay = 3000;

            std::string mainName, mainId;
            rotSplitWorld(cfg.rotationWorld, mainName, mainId);
            const std::string mainNorm = NormalizeWorldName(mainName);
            auto inTarget = [&](bool requireMap) -> bool {
                if (!inWorld || mainNorm.empty() || rotMainName(worldName) != mainNorm) return false;
                return !requireMap || (worldW > 0 && worldH > 0 && !tiles.empty());
            };
            auto rotClearAction = [&]() {
                ++rotGen;
                rotAction = RotAction::None;
                rotActStatus = RotActStatus::Idle;
                rotActionItem = 0;
                rotActionAttempts = 0;
                rotActionAt = 0;
                rotActionDeadline = 0;
                rotActionGen = rotGen;
                rotBreakHits = 0;
                rotBreakNextHitAt = 0;
                rotTx = rotTy = -1;
                rotTpQueue.clear();
            };
            auto rotEnterState = [&](RotState ns, const std::string& why) {
                runtime.Log(std::string("Rot: ") + rotStateName(rotState) + " -> " + rotStateName(ns) +
                            " (" + why + ")");
                rotClearAction();
                rotState = ns;
                rotStateAt = now;
                rotNextAt = 0;
                rotBreakAfterPlaceAt = 0;
                rotBreakHits = 0;
                rotBreakNextHitAt = 0;
                rotLastIdleLog = now;
                rotTargetX = rotTargetY = rotStandX = rotStandY = -1;
            };
            auto rotStartMove = [&](int sx, int sy, bool force) -> int {
                int r = rotStartWalk(sx, sy, force, now);
                if (r != 1) return r;
                rotAction = RotAction::Move;
                rotActStatus = RotActStatus::Pending;
                rotActionAt = now;
                rotActionDeadline = now + 5000 + static_cast<std::uint64_t>(rotTpQueue.size()) * 50;
                rotActionGen = rotGen;
                ++rotActionAttempts;
                rotStandX = sx;
                rotStandY = sy;
                return 1;
            };
            auto rotStartTileAction = [&](RotAction a, int tx, int ty, int item, std::uint64_t timeout) {
                rotAction = a;
                rotActStatus = RotActStatus::Pending;
                rotTx = tx;
                rotTy = ty;
                rotActionItem = item;
                rotActionAt = now;
                rotActionDeadline = now + timeout;
                rotActionGen = rotGen;
                rotBreakHits = 0;
                rotBreakNextHitAt = 0;
                ++rotActionAttempts;
            };
            auto rotPollAction = [&]() -> int {
                if (rotAction == RotAction::None || rotActStatus != RotActStatus::Pending) return 0;
                if (rotActionGen != rotGen) {
                    rotClearAction();
                    return 0;
                }
                if (rotAction == RotAction::Move) {
                    if (now < rotTpNextMs) return 0;
                    if (!rotTpQueue.empty()) {
                        auto p = rotTpQueue.front();
                        rotTpQueue.pop_front();
                        rotSendStateStep(p.first, p.second, p.first < localTileX);
                        rotTpNextMs = now + (rotTpQueue.empty() ? 120 : 15);
                        runtime.DebugLog(true, "Rot: move step (" + std::to_string(p.first) + "," +
                                          std::to_string(p.second) + ")");
                        return 0;
                    }
                    rotActStatus = RotActStatus::Confirmed;
                    return 1;
                }
                const int fg = getLocalTileId(rotTx, rotTy);
                bool ok = false;
                switch (rotAction) {
                    case RotAction::PlaceBlock: ok = fg == rotActionItem; break;
                    case RotAction::BreakBlock: ok = fg == 0; break;
                    case RotAction::PlantSeed: ok = fg == rotActionItem; break;
                    case RotAction::HarvestTree:
                        ok = !(fg == seedId && rotReadyAt(rotTx, rotTy, seedId));
                        break;
                    default: break;
                }
                if (ok) {
                    rotActStatus = RotActStatus::Confirmed;
                    return 1;
                }
                if (now >= rotActionDeadline) {
                    rotActStatus = RotActStatus::Timeout;
                    return -1;
                }
                return 0;
            };
            auto rotPickReady = [&](int& tx, int& ty, bool& anyReady) -> bool {
                anyReady = false;
                tx = -1;
                ty = -1;
                rotZigzagScan([&](int x, int y) -> bool {
                    if (!rotReadyAt(x, y, seedId)) return true;
                    anyReady = true;
                    auto sk = rotSkipUntil.find(y * worldW + x);
                    if (sk != rotSkipUntil.end() && sk->second > now) return true;
                    tx = x;
                    ty = y;
                    return false;
                });
                return tx >= 0;
            };
            auto rotPickPlant = [&](int& tx, int& ty) -> bool {
                tx = -1;
                ty = -1;
                for (int y = 0; y + 1 < worldH; ++y) {
                    for (int x = 0; x < worldW; ++x) {
                        if (getLocalTileId(x, y) != 0) continue;
                        int below = getLocalTileId(x, y + 1);
                        if (below == 0 || (below % 2) != 0) continue;
                        auto sk = rotSkipUntil.find(y * worldW + x);
                        if (sk != rotSkipUntil.end() && sk->second > now) continue;
                        tx = x;
                        ty = y;
                        return true;
                    }
                }
                return false;
            };

            if (extMode != ExtMode::None) {
                const bool isPlant = extMode == ExtMode::Plant;
                const char* tag = isPlant ? "Plant" : "Harvest";
                int extSeed = isPlant ? std::clamp(cfg.plantSeedId, 1, 50000)
                                      : std::clamp(cfg.harvestTreeId, 1, 50000);
                int extBlock = std::max(1, extSeed - 1);
                const std::uint64_t extPlantDelay = rotDelay(cfg.plantDelayMs);
                const std::uint64_t extHarvestDelay = rotDelay(cfg.harvestDelayMs);
                const std::uint64_t extStorageDelay = rotDelay(cfg.plantStorageDelayMs);
                std::string farmTarget = isPlant ? cfg.plantWorld : cfg.harvestWorld;
                const std::string worldsRaw = isPlant ? cfg.plantWorlds : cfg.harvestWorlds;
                if (worldsRaw != extWorldsRaw) {
                    extWorldsRaw = worldsRaw;
                    extWorldTargets.clear();
                    extWorldSeeds.clear();
                    std::string item;
                    std::string all = worldsRaw;
                    all += ";";
                    for (char ch : all) {
                        if (ch == ';') {
                            if (!Trim(item).empty()) {
                                std::string w, d, s;
                                std::size_t p1 = item.find('|');
                                w = Trim(p1 == std::string::npos ? item : item.substr(0, p1));
                                if (p1 != std::string::npos) {
                                    std::size_t p2 = item.find('|', p1 + 1);
                                    d = Trim(p2 == std::string::npos ? item.substr(p1 + 1)
                                                                     : item.substr(p1 + 1, p2 - p1 - 1));
                                    s = p2 == std::string::npos ? std::string() : Trim(item.substr(p2 + 1));
                                }
                                if (!w.empty()) {
                                    extWorldTargets.push_back(d.empty() ? w : w + "|" + d);
                                    int sd = 0;
                                    try { sd = s.empty() ? 0 : std::stoi(s); } catch (...) { sd = 0; }
                                    if (sd <= 0) sd = isPlant ? cfg.plantSeedId : cfg.harvestTreeId;
                                    extWorldSeeds.push_back(std::clamp(sd, 1, 50000));
                                }
                            }
                            item.clear();
                        } else {
                            item += ch;
                        }
                    }
                    if (extWorldTargets.empty() && !Trim(farmTarget).empty()) {
                        extWorldTargets.push_back(farmTarget);
                        extWorldSeeds.push_back(isPlant ? std::clamp(cfg.plantSeedId, 1, 50000)
                                                        : std::clamp(cfg.harvestTreeId, 1, 50000));
                    }
                    if (extWorldIdx >= extWorldTargets.size()) extWorldIdx = 0;
                    if (!extWorldTargets.empty()) {
                        farmTarget = extWorldTargets[extWorldIdx];
                        extSeed = extWorldSeeds[extWorldIdx];
                        extBlock = std::max(1, extSeed - 1);
                    }
                }

                const std::string storageTarget = isPlant ? cfg.plantStorageWorld
                                                         : cfg.harvestStorageWorld;
                auto extLog = [&](const std::string& msg) { runtime.Log(std::string(tag) + ": " + msg); };
                auto extTargetNorm = [&](const std::string& target) -> std::string {
                    std::string world, id;
                    rotSplitWorld(target, world, id);
                    return NormalizeWorldName(world);
                };
                auto extInWorld = [&](const std::string& target, bool requireMap) -> bool {
                    std::string norm = extTargetNorm(target);
                    if (norm.empty() || !inWorld || rotMainName(worldName) != norm) return false;
                    return !requireMap || (worldW > 0 && worldH > 0 && !tiles.empty());
                };
                auto extStateName = [](ExtState s) -> const char* {
                    switch (s) {
                        case ExtState::Init: return "INITIALIZE";
                        case ExtState::Warp: return "WARP";
                        case ExtState::Sync: return "SYNC";
                        case ExtState::Work: return "WORK";
                        case ExtState::Storage: return "STORAGE";
                        case ExtState::Drop: return "DROP";
                        case ExtState::Wait: return "WAIT";
                    }
                    return "?";
                };
                auto extEnter = [&](ExtState ns, const std::string& why) {
                    extLog(std::string(extStateName(extState)) + " -> " + extStateName(ns) +
                           " (" + why + ")");
                    rotClearAction();
                    extState = ns;
                    extRestockAt = 0;
                    extStateAt = now;
                    extNextAt = 0;
                    extLastLog = now;
                    rotTargetX = rotTargetY = rotStandX = rotStandY = -1;
                    if (ns == ExtState::Sync || ns == ExtState::Work) {
                        setModuleStatus((isPlant ? std::string("Planting ") : std::string("Harvesting ")) +
                                        farmTarget);
                    } else if (ns == ExtState::Storage) {
                        setModuleStatus(isPlant ? "Planting - Storage" : "Harvesting - Storage");
                    } else if (ns == ExtState::Drop) {
                        setModuleStatus("Harvesting - Storage");
                    } else if (ns == ExtState::Wait && extDone) {
                        setModuleStatus("Done");
                    }
                };
                auto extBeginWarp = [&](const std::string& target, ExtState after,
                                        const std::string& why) {
                    std::string world, id;
                    rotSplitWorld(target, world, id);
                    std::string norm = NormalizeWorldName(world);
                    if (norm.empty()) {
                        if (now - extLastLog >= 3000) {
                            extLastLog = now;
                            extLog("missing world setting");
                        }
                        extState = ExtState::Wait;
                        extNextAt = now + 1000;
                        return;
                    }
                    extWarpTarget = target;
                    extWarpNorm = norm;
                    extAfterWarp = after;
                    if (after == ExtState::Storage) extSeedTaken = false;
                    rotPendingWorld.clear();
                    rotPendingId.clear();
                    rotPendingSince = 0;
                    rotWarpTries = 0;
                    extEnter(ExtState::Warp, why);
                };
                auto extNextWorld = [&]() -> bool {
                    if (extWorldTargets.empty()) return false;
                    if (extWorldIdx + 1 >= extWorldTargets.size()) {
                        extDone = true;
                        setModuleStatus("Done");
                        return false;
                    }
                    ++extWorldIdx;
                    farmTarget = extWorldTargets[extWorldIdx];
                    extSeed = extWorldSeeds[extWorldIdx];
                    extBlock = std::max(1, extSeed - 1);
                    extDone = false;
                    extBeginWarp(farmTarget, ExtState::Work,
                                 "next world " + std::to_string(extWorldIdx + 1) + "/" +
                                     std::to_string(extWorldTargets.size()));
                    setModuleStatus((isPlant ? std::string("Planting ") : std::string("Harvesting ")) +
                                    farmTarget);
                    return true;
                };
                auto extPickPlant = [&](int& tx, int& ty) -> bool {
                    tx = -1;
                    ty = -1;
                    for (int y = 0; y + 1 < worldH; ++y) {
                        bool reverse = (y & 1) != 0;
                        for (int i = 0; i < worldW; ++i) {
                            int x = reverse ? (worldW - 1 - i) : i;
                            if (getLocalTileId(x, y) != 0) continue;
                            int below = getLocalTileId(x, y + 1);
                            if (below == 0 || (below % 2) != 0) continue;
                            auto sk = rotSkipUntil.find(y * worldW + x);
                            if (sk != rotSkipUntil.end() && sk->second > now) continue;
                            tx = x;
                            ty = y;
                            return true;
                        }
                    }
                    return false;
                };
                auto extPickReady = [&](int& tx, int& ty, bool& anyReady) -> bool {
                    anyReady = false;
                    tx = -1;
                    ty = -1;
                    rotZigzagScan([&](int x, int y) -> bool {
                        if (!rotReadyAt(x, y, extSeed)) return true;
                        anyReady = true;
                        auto sk = rotSkipUntil.find(y * worldW + x);
                        if (sk != rotSkipUntil.end() && sk->second > now) return true;
                        tx = x;
                        ty = y;
                        return false;
                    });
                    return tx >= 0;
                };
                auto extGoAct = [&](int tx, int ty, RotAction act, int item, bool tilePos,
                                    const char* verb) {
                    int dx = -1, dy = -1;
                    if (!rotFindDestination(tx, ty, dx, dy)) {
                        if (now - extLastLog >= 3000) {
                            extLastLog = now;
                            extLog(std::string(verb) + " no path to (" + std::to_string(tx) + "," +
                                   std::to_string(ty) + "), using current pos");
                        }
                        dx = localTileX;
                        dy = localTileY;
                    }
                    rotTargetX = tx;
                    rotTargetY = ty;
                    rotStandX = dx;
                    rotStandY = dy;
                    if (localTileX == dx && localTileY == dy) {
                        if (act == RotAction::PlantSeed) {
                            if (getLocalTileId(tx, ty) != 0) {
                                extNextAt = now + 50;
                                return;
                            }
                            int below = getLocalTileId(tx, ty + 1);
                            if (below == 0 || (below % 2) != 0) {
                                rotSkipUntil[ty * worldW + tx] = now + 500;
                                extNextAt = now + 50;
                                return;
                            }
                        } else if (act == RotAction::HarvestTree) {
                            if (!rotReadyAt(tx, ty, extSeed)) {
                                extNextAt = now + 100;
                                return;
                            }
                        }
                        rotActionAttempts = 0;
                        rotStartTileAction(act, tx, ty, item, tileTimeout);
                        if (tilePos) rotPunchAt(tx, ty, item, true);
                        else rotPunchAt(tx, ty, 18, false);
                        extLog(std::string(verb) + " send (" + std::to_string(tx) + "," +
                               std::to_string(ty) + ") item=" + std::to_string(item));
                        return;
                    }
                    int r = rotStartMove(dx, dy, false);
                    if (r == 1) {
                        extLog(std::string(verb) + " move -> (" + std::to_string(dx) + "," +
                               std::to_string(dy) + ") for (" + std::to_string(tx) + "," +
                               std::to_string(ty) + ")");
                        return;
                    }
                    rotSkipUntil[ty * worldW + tx] = now + 5000;
                    extLog(std::string(verb) + " move failed for (" + std::to_string(tx) + "," +
                           std::to_string(ty) + ")");
                    extNextAt = now + 150;
                };

                if (extMapPending) {
                    extMapPending = false;
                    rotResetCycle();
                    extState = ExtState::Sync;
                    extStateAt = now;
                    extNextAt = 0;
                    extLastLog = now;
                    extLog("map loaded -> SYNC");
                }

                switch (extState) {
                    case ExtState::Init: {
                        if (Trim(farmTarget).empty()) {
                            if (now - extLastLog >= 3000) {
                                extLastLog = now;
                                extLog("farm world not set");
                            }
                            extState = ExtState::Wait;
                            extNextAt = now + 1000;
                            return;
                        }
                        extBeginWarp(farmTarget, ExtState::Work, "initialize");
                        return;
                    }
                    case ExtState::Warp: {
                        if (now < extNextAt) return;
                        if (extInWorld(extWarpTarget, true)) {
                            extLog("warp arrived in " + worldName + " map=" +
                                   std::to_string(worldW) + "x" + std::to_string(worldH));
                            rotPendingWorld.clear();
                            rotPendingId.clear();
                            rotPendingSince = 0;
                            rotWarpTries = 0;
                            extEnter(ExtState::Sync, "warp arrived");
                            return;
                        }
                        if (!rotPendingWorld.empty()) {
                            if (now - rotPendingSince <= 8000) return;
                            extLog("warp timeout target=" + rotPendingWorld + " now=" + worldName);
                            rotPendingWorld.clear();
                            rotPendingId.clear();
                            rotPendingSince = 0;
                            ++rotWarpTries;
                            if (rotWarpTries >= 3) {
                                rotWarpTries = 0;
                                extNextAt = now + 2000;
                                extLog("warp retry limit reached, waiting 2s");
                                return;
                            }
                        }
                        if (!inWorld && !extWarpNorm.empty() &&
                            rotMainName(worldName) == extWarpNorm) {
                            if (now - extLastLog >= 3000) {
                                extLastLog = now;
                                extLog("warp waiting for local spawn in " + worldName);
                            }
                            extNextAt = now + 200;
                            return;
                        }
                        if (rotRequestWarpTo(extWarpTarget, tag)) {
                            extNextAt = now + 150;
                            return;
                        }
                        if (now - extLastLog >= 3000) {
                            extLastLog = now;
                            extLog("warp waiting (world missing/invalid)");
                        }
                        extNextAt = now + 500;
                        return;
                    }
                    case ExtState::Sync: {
                        if (now < extNextAt) return;
                        if (!extInWorld(extWarpTarget, false)) {
                            extEnter(ExtState::Warp, "not in target world");
                            return;
                        }
                        if (worldW <= 0 || worldH <= 0 || tiles.empty()) {
                            extNextAt = now + 200;
                            return;
                        }
                        if (!hasPos || selfNetId == 0) {
                            if (now - extLastLog >= 3000) {
                                extLastLog = now;
                                extLog("SYNC waiting for local spawn");
                            }
                            extNextAt = now + 200;
                            return;
                        }
                        if (!invSynced && now - extStateAt < 1500) {
                            if (now - extLastLog >= 3000) {
                                extLastLog = now;
                                extLog("SYNC waiting for server inventory");
                            }
                            extNextAt = now + 200;
                            return;
                        }
                        if (now - extStateAt < 2000) {
                            extNextAt = now + 100;
                            return;
                        }
                        extEnter(extAfterWarp, "inventory synced map=" +
                                 std::to_string(worldW) + "x" + std::to_string(worldH) +
                                 " seeds=" + std::to_string(invCount(extSeed)) +
                                 " blocks=" + std::to_string(invCount(extBlock)));
                        return;
                    }
                    case ExtState::Work: {
                        if (!isPlant) rotationAutoCollect(cfg, cantTake, now, true, 0);
                        if (rotAction != RotAction::None) {
                            int oc = rotPollAction();
                            if (oc == 0) return;
                            if (oc < 0) {
                                RotAction failed = rotAction;
                                if (rotActionAttempts < 3) {
                                    if (failed == RotAction::Move) {
                                        int r = rotStartMove(rotStandX, rotStandY, true);
                                        if (r == 1) {
                                            extLog("move retry #" +
                                                   std::to_string(rotActionAttempts));
                                            return;
                                        }
                                    } else if (isPlant) {
                                        int fgNow = getLocalTileId(rotTx, rotTy);
                                        if (fgNow == extSeed) {
                                            extLog("plant confirmed late at (" +
                                                   std::to_string(rotTx) + "," +
                                                   std::to_string(rotTy) + ")");
                                            rotClearAction();
                                            extNextAt = now + extPlantDelay;
                                            return;
                                        }
                                        if (fgNow != 0) {
                                            extLog("plant tile occupied at (" +
                                                   std::to_string(rotTx) + "," +
                                                   std::to_string(rotTy) + "), skip");
                                            rotClearAction();
                                            extNextAt = now + 100;
                                            return;
                                        }
                                        rotStartTileAction(failed, rotTx, rotTy, rotActionItem,
                                                           tileTimeout);
                                        rotPunchAt(rotTx, rotTy, rotActionItem, true);
                                        extLog("plant retry #" +
                                               std::to_string(rotActionAttempts));
                                        return;
                                    } else {
                                        if (!rotReadyAt(rotTx, rotTy, extSeed)) {
                                            extLog("harvest tree no longer ready, skip retry");
                                            rotClearAction();
                                            extNextAt = now + 100;
                                            return;
                                        }
                                        rotStartTileAction(failed, rotTx, rotTy, extSeed,
                                                           tileTimeout);
                                        rotPunchAt(rotTx, rotTy, 18, false);
                                        extLog("harvest retry #" +
                                               std::to_string(rotActionAttempts));
                                        return;
                                    }
                                }
                                if (failed == RotAction::Move) {
                                    extLog("move failed after " +
                                           std::to_string(rotActionAttempts) + " attempts");
                                    rotClearAction();
                                    extNextAt = now + 300;
                                    return;
                                }
                                int skx = rotTx;
                                int sky = rotTy;
                                if (skx >= 0 && sky >= 0 && skx < worldW && sky < worldH) {
                                    rotSkipUntil[sky * worldW + skx] = now + 5000;
                                }
                                extLog(std::string(isPlant ? "plant" : "harvest") +
                                       " failed after " + std::to_string(rotActionAttempts) +
                                       " attempts; skip tile");
                                rotClearAction();
                                extNextAt = now + 150;
                                return;
                            }
                            RotAction done = rotAction;
                            if (done == RotAction::Move) {
                                extLog("move confirmed at (" + std::to_string(rotStandX) + "," +
                                       std::to_string(rotStandY) + ")");
                                rotClearAction();
                                extNextAt = now + 30;
                            } else if (isPlant) {
                                extLog("plant confirmed at (" + std::to_string(rotTx) + "," +
                                       std::to_string(rotTy) + ") seeds=" +
                                       std::to_string(invCount(extSeed)));
                                rotClearAction();
                                extNextAt = now + extPlantDelay;
                            } else {
                                extLog("harvest confirmed at (" + std::to_string(rotTx) + "," +
                                       std::to_string(rotTy) + ")");
                                rotationAutoCollect(cfg, cantTake, now, true, 0);
                                rotClearAction();
                                extNextAt = now + extHarvestDelay;
                            }
                            return;
                        }
                        if (now < extNextAt) return;
                        if (isPlant) {
                            int tx = -1, ty = -1;
                            if (!extPickPlant(tx, ty)) {
                                if (extNextWorld()) return;
                                if (now - extLastLog >= 3000) {
                                    extLastLog = now;
                                    extLog(extDone ? "all worlds done" : "no plantable tile left, waiting");
                                }
                                extNextAt = now + 1000;
                                return;
                            }
                            if (invCount(extSeed) <= 0) {
                                if (Trim(storageTarget).empty()) {
                                    if (now - extLastLog >= 3000) {
                                        extLastLog = now;
                                        extLog("no seeds and storage world not set");
                                    }
                                    extNextAt = now + 2000;
                                    return;
                                }
                                if (extRestockAt == 0) {
                                    extRestockAt = now + extStorageDelay;
                                    extLog("no seeds, waiting " +
                                           std::to_string(extStorageDelay) +
                                           "ms before storage");
                                    extNextAt = extRestockAt;
                                    return;
                                }
                                extRestockAt = 0;
                                extBeginWarp(storageTarget, ExtState::Storage,
                                             "no seeds -> storage");
                                return;
                            }
                            extRestockAt = 0;
                            extGoAct(tx, ty, RotAction::PlantSeed, extSeed, true, "plant");
                            return;
                        }
                        if (cfg.harvestUseFuel && now >= extFuelAt) {
                            int fuel = 0;
                            if ((extFuelMask & 1) == 0 && invCount(1746) > 0) {
                                fuel = 1746;
                                extFuelMask |= 1;
                            } else if ((extFuelMask & 2) == 0 && invCount(1966) > 0) {
                                fuel = 1966;
                                extFuelMask |= 2;
                            }
                            if (fuel != 0) {
                                GameUpdatePacket wp{};
                                wp.packetType = static_cast<std::uint8_t>(GamePacketType::ItemActivateRequest);
                                wp.value = static_cast<std::uint32_t>(fuel);
                                sendGame(wp);
                                extFuelAt = now + 700;
                                extLog("wear fuel item=" + std::to_string(fuel));
                                return;
                            }
                        }
                        int blocks = invCount(extBlock);
                        if (cfg.harvestTrash && blocks >= 200) {
                            char body[200];
                            std::snprintf(body, sizeof(body),
                                          "action|dialog_return\ndialog_name|trash_item\nitemID|%d|\ncount|200\n",
                                          extBlock);
                            runtime.QueueText(2, body);
                            extLog("trash block=" + std::to_string(extBlock) + " count=200");
                            extNextAt = now + 1000;
                            return;
                        }
                        if (blocks >= 200) {
                            if (Trim(storageTarget).empty()) {
                                if (now - extLastLog >= 3000) {
                                    extLastLog = now;
                                    extLog("blocks=" + std::to_string(blocks) +
                                           " but storage world not set");
                                }
                                extNextAt = now + 2000;
                                return;
                            }
                            extDropItem = 0;
                            extDropSent = false;
                            extDropTries = 0;
                            extBeginWarp(storageTarget, ExtState::Drop,
                                         "blocks=" + std::to_string(blocks) + " >= 200");
                            return;
                        }
                        int tx = -1, ty = -1;
                        bool anyReady = false;
                        if (!extPickReady(tx, ty, anyReady)) {
                            if (!anyReady && extNextWorld()) return;
                            if (now - extLastLog >= 3000) {
                                extLastLog = now;
                                extLog(anyReady ? "waiting skipped ready tree cooldown"
                                                : (extDone ? "all worlds done" : "no ready tree, waiting"));
                            }
                            extNextAt = now + 1000;
                            return;
                        }
                        extGoAct(tx, ty, RotAction::HarvestTree, extSeed, false, "harvest");
                        return;
                    }
                    case ExtState::Storage: {
                        if (!isPlant) {
                            extEnter(ExtState::Work, "storage not used");
                            return;
                        }
                        if (rotAction != RotAction::None) {
                            int oc = rotPollAction();
                            if (oc == 0) return;
                            if (oc < 0) {
                                if (rotAction == RotAction::Move && rotActionAttempts < 3) {
                                    int r = rotStartMove(rotStandX, rotStandY, true);
                                    if (r == 1) {
                                        extLog("collect move retry #" +
                                               std::to_string(rotActionAttempts));
                                        return;
                                    }
                                }
                                rotClearAction();
                                extNextAt = now + 150;
                                return;
                            }
                            rotClearAction();
                            extNextAt = now + 30;
                            return;
                        }
                        if (now < extStateAt + extStorageDelay) return;
                        if (extSeedTaken && invCount(extSeed) > 0) {
                            extBeginWarp(farmTarget, ExtState::Work,
                                         "seed in inventory -> farm");
                            return;
                        }
                        if (now < extNextAt) return;
                        const BotDrop* target = nullptr;
                        float best = 1e30f;
                        for (const auto& d : drops) {
                            if (!d.hasPos || d.itemId != extSeed) continue;
                            if (pendingCollected.count(d.netId)) continue;
                            if (d.seenAt != 0 && now < d.seenAt + 250) continue;
                            float ddx = std::fabs(posPx - d.px);
                            float ddy = std::fabs(posPy - d.py);
                            float dist = std::max(ddx, ddy) / 32.0f;
                            if (dist < best) {
                                best = dist;
                                target = &d;
                            }
                        }
                        if (!target) {
                            if (now - extStateAt < 1500) {
                                extNextAt = now + 100;
                                return;
                            }
                            if (now - extLastLog >= 3000) {
                                extLastLog = now;
                                extLog("no seed drops in storage, waiting for seed in inventory");
                            }
                            extNextAt = now + 1000;
                            return;
                        }
                        if (best <= 5.0f) {
                            if (rotationAutoCollect(cfg, cantTake, now, true, extSeed)) {
                                extSeedTaken = true;
                                extLog("seed drop collect sent, waiting inventory");
                                extNextAt = now + 100;
                                return;
                            }
                            if (now - extLastLog >= 2000) {
                                extLastLog = now;
                                extLog("waiting to collect seed drops");
                            }
                            extNextAt = now + 100;
                            return;
                        }
                        int tx = static_cast<int>(target->px / 32.0f);
                        int ty = static_cast<int>(target->py / 32.0f);
                        int dx = -1, dy = -1;
                        if (!rotFindDestination(tx, ty, dx, dy)) {
                            if (now - extLastLog >= 3000) {
                                extLastLog = now;
                                extLog("no path to seed drop at (" + std::to_string(tx) + "," +
                                       std::to_string(ty) + ")");
                            }
                            extNextAt = now + 1000;
                            return;
                        }
                        if (localTileX == dx && localTileY == dy) {
                            extNextAt = now + 100;
                            return;
                        }
                        rotTargetX = tx;
                        rotTargetY = ty;
                        rotStandX = dx;
                        rotStandY = dy;
                        int r = rotStartMove(dx, dy, false);
                        if (r == 1) return;
                        if (now - extLastLog >= 3000) {
                            extLastLog = now;
                            extLog("cannot move to seed drop at (" + std::to_string(tx) + "," +
                                   std::to_string(ty) + ")");
                        }
                        extNextAt = now + 300;
                        return;
                    }
                    case ExtState::Drop: {
                        if (isPlant) {
                            extEnter(ExtState::Work, "drop not used");
                            return;
                        }
                        if (rotAction != RotAction::None) rotClearAction();
                        auto dialogBusy = [&]() -> bool {
                            std::lock_guard<std::mutex> lk(runtime.mu);
                            return runtime.pendingDialog != BotPendingDialog::None;
                        };
                        auto advanceDrop = [&]() {
                            if (extDropItem == extSeed && invCount(extBlock) > 0) {
                                extDropItem = extBlock;
                            } else {
                                extDropItem = 0;
                            }
                            extDropSent = false;
                            extDropTries = 0;
                            extNextAt = now + 100;
                        };
                        if (extDropItem == 0 && !extDropSent) {
                            if (invCount(extSeed) > 0) {
                                extDropItem = extSeed;
                                extDropTries = 0;
                                extDropGuardSteps = 0;
                                extNextAt = now + 100;
                                return;
                            }
                            if (invCount(extBlock) > 0) {
                                extDropItem = extBlock;
                                extDropTries = 0;
                                extDropGuardSteps = 0;
                                extNextAt = now + 100;
                                return;
                            }
                            extLog("drops done -> back to farm");
                            extBeginWarp(farmTarget, ExtState::Work, "drop done");
                            return;
                        }
                        if (extDropItem == 0) {
                            extDropSent = false;
                            return;
                        }
                        if (now < extNextAt) return;
                        if (extDropSent && dropBlockedAt > extDropSentAt) {
                            dropBlockedAt = 0;
                            {
                                std::lock_guard<std::mutex> lk(runtime.mu);
                                if (runtime.pendingDialog == BotPendingDialog::Drop &&
                                    runtime.pendingItemId == static_cast<std::uint32_t>(extDropItem)) {
                                    runtime.pendingDialog = BotPendingDialog::None;
                                }
                            }
                            if (extDropGuardSteps < 8 && rotGuardStep(cfg.moveDropMode == 1)) {
                                ++extDropGuardSteps;
                                extDropSent = false;
                                extDropTries = 0;
                                extLog("drop blocked -> step #" + std::to_string(extDropGuardSteps));
                                extNextAt = now + 250;
                                return;
                            }
                            extLog("drop blocked, cannot step");
                            extDropSent = false;
                            extDropTries = 3;
                            extNextAt = now + 400;
                            return;
                        }
                        if (!extDropSent) {
                            if (dialogBusy()) {
                                if (now - extLastLog >= 3000) {
                                    extLastLog = now;
                                    extLog("drop waiting dialog clear");
                                }
                                extNextAt = now + 100;
                                return;
                            }
                            int cnt = invCount(extDropItem);
                            if (cnt <= 0) {
                                advanceDrop();
                                return;
                            }
                            if (extDropTries >= 3) {
                                extLog("drop failed after 3 tries item=" +
                                       std::to_string(extDropItem) + " left=" +
                                       std::to_string(cnt));
                                advanceDrop();
                                return;
                            }
                            {
                                std::lock_guard<std::mutex> lk(runtime.mu);
                                runtime.pendingDialog = BotPendingDialog::Drop;
                                runtime.pendingItemId =
                                    static_cast<std::uint32_t>(extDropItem);
                                runtime.pendingCount = static_cast<std::uint32_t>(cnt);
                            }
                            char body[160];
                            std::snprintf(body, sizeof(body), "action|drop\n|itemID|%d\n",
                                          extDropItem);
                            runtime.QueueText(2, body);
                            extLog("drop item=" + std::to_string(extDropItem) + " count=" +
                                   std::to_string(cnt));
                            extDropSent = true;
                            extDropSentAt = now;
                            ++extDropTries;
                            extNextAt = now + 200;
                            return;
                        }
                        if (dialogBusy()) {
                            if (now - extDropSentAt > 4000) {
                                std::lock_guard<std::mutex> lk(runtime.mu);
                                if (runtime.pendingDialog == BotPendingDialog::Drop &&
                                    runtime.pendingItemId ==
                                        static_cast<std::uint32_t>(extDropItem)) {
                                    runtime.pendingDialog = BotPendingDialog::None;
                                }
                                extLog("drop dialog timeout item=" +
                                       std::to_string(extDropItem));
                                extDropSent = false;
                                extNextAt = now + 500;
                                return;
                            }
                            extNextAt = now + 100;
                            return;
                        }
                        if (now - extDropSentAt < 800) {
                            extNextAt = now + 100;
                            return;
                        }
                        if (invCount(extDropItem) <= 0) {
                            extLog("drop confirmed item=" + std::to_string(extDropItem));
                            advanceDrop();
                            return;
                        }
                        if (now - extDropSentAt > 1500) {
                            extDropSent = false;
                            extNextAt = now + 100;
                        } else {
                            extNextAt = now + 100;
                        }
                        return;
                    }
                    case ExtState::Wait: {
                        if (now < extNextAt) return;
                        extState = ExtState::Init;
                        extNextAt = 0;
                        return;
                    }
                }
                return;
            }

            if (rotState != RotState::Init && rotState != RotState::Warp &&
                rotState != RotState::Sync && rotState != RotState::Recovery &&
                rotState != RotState::Idle && !inTarget(true)) {
                rotEnterState(RotState::Recovery, "world not ready");
                return;
            }

            switch (rotState) {
                case RotState::Init: {
                    rotEnterState(RotState::Warp, "initialize");
                    return;
                }
                case RotState::Warp: {
                    if (now < rotNextAt) return;
                    if (!rotPendingWorld.empty()) {
                        bool arrived = inWorld &&
                                       (mainNorm.empty() || rotMainName(worldName) == mainNorm) &&
                                       worldW > 0 && worldH > 0 && !tiles.empty();
                        if (arrived) {
                            runtime.Log("Rot: warp arrived in " + worldName + " map=" +
                                        std::to_string(worldW) + "x" + std::to_string(worldH));
                            rotPendingWorld.clear();
                            rotPendingId.clear();
                            rotPendingSince = 0;
                            rotWarpTries = 0;
                            rotEnterState(RotState::Sync, "warp arrived");
                            return;
                        }
                        if (now - rotPendingSince <= 8000) return;
                        runtime.Log("Rot: warp timeout target=" + rotPendingWorld + " id=" + rotPendingId +
                                    " now=" + worldName);
                        rotPendingWorld.clear();
                        rotPendingId.clear();
                        rotPendingSince = 0;
                        ++rotWarpTries;
                        if (rotWarpTries >= 3) {
                            rotWarpTries = 0;
                            rotNextAt = now + 2000;
                            runtime.Log("Rot: WARP retry limit reached, waiting 2s");
                            return;
                        }
                    }
                    if (!inWorld && !mainNorm.empty() && rotMainName(worldName) == mainNorm) {
                        if (now - rotLastIdleLog >= 3000) {
                            rotLastIdleLog = now;
                            runtime.Log("Rot: WARP waiting for local spawn in " + worldName);
                        }
                        rotNextAt = now + 200;
                        return;
                    }
                    if (rotRequestWarpTo(cfg.rotationWorld, "Rotation")) {
                        rotNextAt = now + 150;
                        return;
                    }
                    if (now - rotLastIdleLog >= 3000) {
                        rotLastIdleLog = now;
                        runtime.Log("Rot: WARP waiting (world missing/invalid)");
                    }
                    rotNextAt = now + 500;
                    return;
                }
                case RotState::Sync: {
                    if (now < rotNextAt) return;
                    if (!inTarget(false)) {
                        rotEnterState(RotState::Warp, "not in target world");
                        return;
                    }
                    if (worldW <= 0 || worldH <= 0 || tiles.empty()) {
                        rotNextAt = now + 200;
                        return;
                    }
                    if (!hasPos || selfNetId == 0 || (!rotPosFresh && now - rotStateAt < settleDelay)) {
                        if (now - rotLastIdleLog >= 3000) {
                            rotLastIdleLog = now;
                            runtime.Log("Rot: SYNC waiting for local spawn");
                        }
                        rotNextAt = now + 200;
                        return;
                    }
                    if (!invSynced && now - rotStateAt < 1500) {
                        if (now - rotLastIdleLog >= 3000) {
                            rotLastIdleLog = now;
                            runtime.Log("Rot: SYNC waiting for server inventory");
                        }
                        rotNextAt = now + 200;
                        return;
                    }
                    if (now - rotStateAt < settleDelay) {
                        rotNextAt = now + 100;
                        return;
                    }
                    rotEnterState(RotState::CheckBp, "inventory synced map=" +
                                  std::to_string(worldW) + "x" + std::to_string(worldH) +
                                  " blocks=" + std::to_string(invCount(blockId)) +
                                  " seeds=" + std::to_string(invCount(seedId)));
                    return;
                }
                case RotState::CheckBp: {
                    if (now < rotNextAt) return;
                    int blocks = invCount(blockId);
                    int seeds = invCount(seedId);
                    std::string inv = "blocks=" + std::to_string(blocks) + " seeds=" + std::to_string(seeds);
                    if (blocks > 0) {
                        rotEnterState(RotState::PutBreak, inv + " -> PUTBREAK");
                        return;
                    }
                    rotEnterState(RotState::Harvest, inv + " -> HARVEST");
                    return;
                }
                case RotState::Harvest: {
                    if (rotAction != RotAction::None) {
                        int oc = rotPollAction();
                        if (oc == 0) return;
                        if (oc < 0) {
                            RotAction failed = rotAction;
                            if (rotActionAttempts < 3) {
                                if (failed == RotAction::Move) {
                                    int r = rotStartMove(rotStandX, rotStandY, true);
                                    if (r == 1) {
                                        runtime.Log("Rot: harvest move retry #" +
                                                    std::to_string(rotActionAttempts));
                                        return;
                                    }
                                } else {
                                    if (!rotReadyAt(rotTx, rotTy, treeId)) {
                                        runtime.Log("Rot: harvest tree no longer ready, skip retry");
                                        rotClearAction();
                                        rotNextAt = now + 100;
                                        return;
                                    }
                                    rotStartTileAction(failed, rotTx, rotTy, treeId, tileTimeout);
                                    rotPunchAt(rotTx, rotTy, 18, false);
                                    runtime.Log(std::string("Rot: harvest ") + rotActionName(failed) +
                                                " retry #" + std::to_string(rotActionAttempts));
                                    return;
                                }
                            }
                            if (failed == RotAction::Move) {
                                runtime.Log("Rot: harvest move failed after " +
                                            std::to_string(rotActionAttempts) + " attempts");
                                rotEnterState(RotState::Recovery, "harvest move timeout");
                                return;
                            }
                            int skx = rotTx;
                            int sky = rotTy;
                            if (skx >= 0 && sky >= 0 && skx < worldW && sky < worldH) {
                                rotSkipUntil[sky * worldW + skx] = now + 5000;
                            }
                            rotActStatus = RotActStatus::Failed;
                            runtime.Log(std::string("Rot: harvest ") + rotActionName(failed) +
                                        " failed after " + std::to_string(rotActionAttempts) +
                                        " attempts; skip tile");
                            rotClearAction();
                            rotNextAt = now + 150;
                            return;
                        }
                        RotAction done = rotAction;
                        int dx = done == RotAction::Move ? rotStandX : rotTx;
                        int dy = done == RotAction::Move ? rotStandY : rotTy;
                        if (done == RotAction::HarvestTree) {
                            runtime.Log("Rot: harvest confirmed at (" + std::to_string(dx) + "," +
                                        std::to_string(dy) + ")");
                            rotationAutoCollect(cfg, cantTake, now, true, 0);
                        } else {
                            runtime.Log(std::string("Rot: ") + rotActionName(done) + " confirmed at (" +
                                        std::to_string(dx) + "," + std::to_string(dy) + ")");
                        }
                        rotClearAction();
                        rotNextAt = now + (done == RotAction::Move ? 30 :
                            (done == RotAction::HarvestTree ? harvestDelay : placeDelay));
                        return;
                    }
                    if (now < rotNextAt) return;
                    if (maxBlock > 0 && invCount(blockId) > maxBlock) {
                        rotEnterState(RotState::PutBreak, "blocks=" + std::to_string(invCount(blockId)) +
                                      " > max " + std::to_string(maxBlock));
                        return;
                    }
                    bool anyReady = false;
                    int tx = -1, ty = -1;
                    if (!rotPickReady(tx, ty, anyReady)) {
                        if (anyReady) {
                            if (now - rotLastIdleLog >= 3000) {
                                rotLastIdleLog = now;
                                runtime.Log("Rot: HARVEST waiting for skipped ready tree cooldown");
                            }
                            rotNextAt = now + 300;
                            return;
                        }
                        rotEnterState(RotState::Plant, "no ready tree, blocks=" +
                                      std::to_string(invCount(blockId)) + " seeds=" +
                                      std::to_string(invCount(seedId)) + " -> PLANT");
                        return;
                    }
                    int dx = -1, dy = -1;
                    if (!rotFindDestination(tx, ty, dx, dy)) {
                        if (now - rotLastIdleLog >= 3000) {
                            rotLastIdleLog = now;
                            runtime.Log("Rot: harvest no path to (" + std::to_string(tx) + "," +
                                        std::to_string(ty) + ") from (" + std::to_string(localTileX) +
                                        "," + std::to_string(localTileY) + "), punch from current pos");
                        }
                        dx = localTileX;
                        dy = localTileY;
                    }
                    rotTargetX = tx;
                    rotTargetY = ty;
                    rotStandX = dx;
                    rotStandY = dy;
                    if (localTileX == dx && localTileY == dy) {
                        if (!rotReadyAt(tx, ty, treeId)) {
                            rotNextAt = now + 100;
                            return;
                        }
                        rotActionAttempts = 0;
                        rotStartTileAction(RotAction::HarvestTree, tx, ty, treeId, tileTimeout);
                        rotPunchAt(tx, ty, 18, false);
                        runtime.Log("Rot: harvest (" + std::to_string(tx) + "," + std::to_string(ty) +
                                    ") stand (" + std::to_string(dx) + "," + std::to_string(dy) + ") send");
                        return;
                    }
                    int r = rotStartMove(dx, dy, false);
                    if (r == 1) {
                        runtime.Log("Rot: harvest move -> stand (" + std::to_string(dx) + "," +
                                    std::to_string(dy) + ") for (" + std::to_string(tx) + "," +
                                    std::to_string(ty) + ")");
                        return;
                    }
                    rotSkipUntil[ty * worldW + tx] = now + 5000;
                    runtime.Log("Rot: harvest move failed to start for (" + std::to_string(tx) + "," +
                                std::to_string(ty) + ")");
                    rotNextAt = now + 150;
                    return;
                }
                case RotState::PutBreak: {
                    if (rotBreakAfterPlaceAt != 0) {
                        if (now < rotBreakAfterPlaceAt) return;
                        rotBreakAfterPlaceAt = 0;
                        rotActionAttempts = 0;
                        rotStartTileAction(RotAction::BreakBlock, rotTargetX, rotTargetY, blockId, tileTimeout);
                        rotPunchAt(rotTargetX, rotTargetY, 18, false);
                        rotBreakHits = 1;
                        rotBreakNextHitAt = now + breakDelay;
                        runtime.Log("Rot: PUTBREAK punch 1/4 (" + std::to_string(rotTargetX) + "," +
                                    std::to_string(rotTargetY) + ")");
                        return;
                    }
                    if (rotAction == RotAction::BreakBlock &&
                        rotActStatus == RotActStatus::Pending &&
                        rotBreakHits > 0 && rotBreakHits < 4 &&
                        getLocalTileId(rotTx, rotTy) != 0) {
                        if (now < rotBreakNextHitAt) return;
                        rotPunchAt(rotTx, rotTy, 18, false);
                        ++rotBreakHits;
                        rotActionAt = now;
                        rotActionDeadline = now + tileTimeout;
                        rotBreakNextHitAt = now + breakDelay;
                        runtime.Log("Rot: PUTBREAK punch " + std::to_string(rotBreakHits) + "/4 (" +
                                    std::to_string(rotTx) + "," + std::to_string(rotTy) + ")");
                        return;
                    }
                    if (rotAction != RotAction::None) {
                        int oc = rotPollAction();
                        if (oc == 0) return;
                        if (oc < 0) {
                            RotAction failed = rotAction;
                            int fgNow = getLocalTileId(rotTx, rotTy);
                            if (failed == RotAction::PlaceBlock && fgNow == blockId) {
                                runtime.Log("Rot: PUTBREAK place confirmed late at (" +
                                            std::to_string(rotTx) + "," + std::to_string(rotTy) + ")");
                                std::uint64_t placeStartedAt = rotActionAt;
                                rotClearAction();
                                rotBreakAfterPlaceAt = std::max(now, placeStartedAt + placeDelay);
                                return;
                            }
                            if (failed == RotAction::BreakBlock && fgNow == 0) {
                                runtime.Log("Rot: PUTBREAK punch confirmed late at (" +
                                            std::to_string(rotTx) + "," + std::to_string(rotTy) + ")");
                                std::uint64_t breakStartedAt = rotActionAt;
                                rotationAutoCollect(cfg, cantTake, now, true, 0);
                                rotClearAction();
                                rotNextAt = std::max(now, breakStartedAt + breakDelay);
                                return;
                            }
                            if (failed == RotAction::PlaceBlock && fgNow != 0) {
                                runtime.Log("Rot: PUTBREAK target occupied, clearing (" +
                                            std::to_string(rotTx) + "," + std::to_string(rotTy) + ")");
                                rotActionAttempts = 0;
                                rotStartTileAction(RotAction::BreakBlock, rotTx, rotTy, blockId, tileTimeout);
                                rotPunchAt(rotTx, rotTy, 18, false);
                                rotBreakHits = 1;
                                rotBreakNextHitAt = now + breakDelay;
                                return;
                            }
                            if (rotActionAttempts < 3) {
                                rotStartTileAction(failed, rotTx, rotTy, rotActionItem, tileTimeout);
                                if (failed == RotAction::PlaceBlock) {
                                    rotPunchAt(rotTx, rotTy, blockId, false);
                                } else {
                                    rotPunchAt(rotTx, rotTy, 18, false);
                                    rotBreakHits = 1;
                                    rotBreakNextHitAt = now + breakDelay;
                                }
                                runtime.Log(std::string("Rot: PUTBREAK ") + rotActionName(failed) +
                                            " retry #" + std::to_string(rotActionAttempts) +
                                            " at (" + std::to_string(rotTx) + "," +
                                            std::to_string(rotTy) + ")");
                                return;
                            }
                            int skx = rotTx;
                            int sky = rotTy;
                            if (skx >= 0 && sky >= 0 && skx < worldW && sky < worldH) {
                                rotSkipUntil[sky * worldW + skx] = now + 5000;
                            }
                            rotActStatus = RotActStatus::Failed;
                            runtime.Log(std::string("Rot: PUTBREAK ") + rotActionName(failed) +
                                        " failed after " + std::to_string(rotActionAttempts) +
                                        " attempts; backoff (" + std::to_string(skx) + "," +
                                        std::to_string(sky) + ") blocks=" +
                                        std::to_string(invCount(blockId)));
                            rotClearAction();
                            rotNextAt = now + 1000;
                            return;
                        }
                        RotAction done = rotAction;
                        int dx = rotTx;
                        int dy = rotTy;
                        if (done == RotAction::PlaceBlock) {
                            runtime.Log("Rot: PUTBREAK place confirmed (" + std::to_string(dx) + "," +
                                        std::to_string(dy) + ") blocks=" +
                                        std::to_string(invCount(blockId)));
                            std::uint64_t placeStartedAt = rotActionAt;
                            rotClearAction();
                            rotBreakAfterPlaceAt = std::max(now, placeStartedAt + placeDelay);
                            return;
                        }
                        runtime.Log("Rot: PUTBREAK punch confirmed (" + std::to_string(dx) + "," +
                                    std::to_string(dy) + ") blocks=" +
                                    std::to_string(invCount(blockId)) + " seeds=" +
                                    std::to_string(invCount(seedId)));
                        std::uint64_t breakStartedAt = rotActionAt;
                        rotationAutoCollect(cfg, cantTake, now, true, 0);
                        rotClearAction();
                        rotNextAt = std::max(now, breakStartedAt + breakDelay);
                        return;
                    }
                    if (now < rotNextAt) return;
                    if (invCount(blockId) <= 0) {
                        rotEnterState(RotState::Plant, "no blocks -> PLANT");
                        return;
                    }
                    if (!hasPos) {
                        rotEnterState(RotState::Recovery, "PUTBREAK no position");
                        return;
                    }
                    const int tx = localTileX + 1;
                    const int ty = localTileY;
                    if (tx < 0 || ty < 0 || tx >= worldW || ty >= worldH) {
                        if (now - rotLastIdleLog >= 3000) {
                            rotLastIdleLog = now;
                            runtime.Log("Rot: PUTBREAK target out of map (" + std::to_string(tx) + "," +
                                        std::to_string(ty) + ")");
                        }
                        rotNextAt = now + 1000;
                        return;
                    }
                    auto sk = rotSkipUntil.find(ty * worldW + tx);
                    if (sk != rotSkipUntil.end() && sk->second > now) {
                        rotNextAt = now + 300;
                        return;
                    }
                    int fg = getLocalTileId(tx, ty);
                    rotTargetX = tx;
                    rotTargetY = ty;
                    rotActionAttempts = 0;
                    if (fg != 0) {
                        rotStartTileAction(RotAction::BreakBlock, tx, ty, blockId, tileTimeout);
                        rotPunchAt(tx, ty, 18, false);
                        rotBreakHits = 1;
                        rotBreakNextHitAt = now + breakDelay;
                        runtime.Log("Rot: PUTBREAK clear existing (" + std::to_string(tx) + "," +
                                    std::to_string(ty) + ") fg=" + std::to_string(fg));
                        return;
                    }
                    rotStartTileAction(RotAction::PlaceBlock, tx, ty, blockId, tileTimeout);
                    rotPunchAt(tx, ty, blockId, false);
                    runtime.Log("Rot: PUTBREAK place send (" + std::to_string(tx) + "," +
                                std::to_string(ty) + ") blocks=" + std::to_string(invCount(blockId)));
                    return;
                }
                case RotState::Plant: {
                    if (rotAction != RotAction::None) {
                        int oc = rotPollAction();
                        if (oc == 0) return;
                        if (oc < 0) {
                            RotAction failed = rotAction;
                            if (rotActionAttempts < 3) {
                                if (failed == RotAction::Move) {
                                    int r = rotStartMove(rotStandX, rotStandY, true);
                                    if (r == 1) {
                                        runtime.Log("Rot: plant move retry #" +
                                                    std::to_string(rotActionAttempts));
                                        return;
                                    }
                                } else {
                                    int fgNow = getLocalTileId(rotTx, rotTy);
                                    if (fgNow == seedId) {
                                        runtime.Log("Rot: plant confirmed late at (" +
                                                    std::to_string(rotTx) + "," + std::to_string(rotTy) + ")");
                                        rotClearAction();
                                        rotNextAt = now + plantDelay;
                                        return;
                                    }
                                    if (fgNow != 0) {
                                        runtime.Log("Rot: plant tile occupied at (" +
                                                    std::to_string(rotTx) + "," + std::to_string(rotTy) +
                                                    "), skip");
                                        rotClearAction();
                                        rotNextAt = now + 100;
                                        return;
                                    }
                                    rotStartTileAction(failed, rotTx, rotTy, rotActionItem, tileTimeout);
                                    rotPunchAt(rotTx, rotTy, rotActionItem, true);
                                    runtime.Log(std::string("Rot: plant ") + rotActionName(failed) +
                                                " retry #" + std::to_string(rotActionAttempts) +
                                                " at (" + std::to_string(rotTx) + "," +
                                                std::to_string(rotTy) + ")");
                                    return;
                                }
                            }
                            if (failed == RotAction::Move) {
                                runtime.Log("Rot: plant move failed after " +
                                            std::to_string(rotActionAttempts) + " attempts");
                                rotEnterState(RotState::Recovery, "plant move timeout");
                                return;
                            }
                            int skx = rotTx;
                            int sky = rotTy;
                            if (skx >= 0 && sky >= 0 && skx < worldW && sky < worldH) {
                                rotSkipUntil[sky * worldW + skx] = now + 5000;
                            }
                            rotActStatus = RotActStatus::Failed;
                            runtime.Log(std::string("Rot: plant ") + rotActionName(failed) +
                                        " failed after " + std::to_string(rotActionAttempts) +
                                        " attempts; skip tile");
                            rotClearAction();
                            rotNextAt = now + 150;
                            return;
                        }
                        RotAction done = rotAction;
                        int dx = done == RotAction::Move ? rotStandX : rotTx;
                        int dy = done == RotAction::Move ? rotStandY : rotTy;
                        runtime.Log(std::string("Rot: ") + rotActionName(done) + " confirmed at (" +
                                    std::to_string(dx) + "," + std::to_string(dy) + ") seeds=" +
                                    std::to_string(invCount(seedId)));
                        rotClearAction();
                        rotNextAt = now + (done == RotAction::Move ? 30 : plantDelay);
                        return;
                    }
                    if (now < rotNextAt) return;
                    if (invCount(seedId) <= 0) {
                        rotEnterState(RotState::CheckBp, "no seeds -> CHECK_BP");
                        rotNextAt = now + 500;
                        return;
                    }
                    int tx = -1, ty = -1;
                    if (!rotPickPlant(tx, ty)) {
                        rotEnterState(RotState::CheckBp, "no plantable tile seeds=" +
                                      std::to_string(invCount(seedId)) + " -> CHECK_BP");
                        rotNextAt = now + 500;
                        return;
                    }
                    int dx = -1, dy = -1;
                    if (!rotFindDestination(tx, ty, dx, dy)) {
                        if (now - rotLastIdleLog >= 3000) {
                            rotLastIdleLog = now;
                            runtime.Log("Rot: plant no path to (" + std::to_string(tx) + "," +
                                        std::to_string(ty) + ") from (" + std::to_string(localTileX) +
                                        "," + std::to_string(localTileY) + "), plant from current pos");
                        }
                        dx = localTileX;
                        dy = localTileY;
                    }
                    rotTargetX = tx;
                    rotTargetY = ty;
                    rotStandX = dx;
                    rotStandY = dy;
                    if (localTileX == dx && localTileY == dy) {
                        if (getLocalTileId(tx, ty) != 0) {
                            rotNextAt = now + 50;
                            return;
                        }
                        int below = getLocalTileId(tx, ty + 1);
                        if (below == 0 || (below % 2) != 0) {
                            rotSkipUntil[ty * worldW + tx] = now + 500;
                            rotNextAt = now + 50;
                            return;
                        }
                        rotActionAttempts = 0;
                        rotStartTileAction(RotAction::PlantSeed, tx, ty, seedId, tileTimeout);
                        rotPunchAt(tx, ty, seedId, true);
                        runtime.Log("Rot: plant (" + std::to_string(tx) + "," + std::to_string(ty) +
                                    ") send seeds=" + std::to_string(invCount(seedId)));
                        return;
                    }
                    int r = rotStartMove(dx, dy, false);
                    if (r == 1) {
                        runtime.Log("Rot: plant move -> (" + std::to_string(dx) + "," +
                                    std::to_string(dy) + ") for (" + std::to_string(tx) + "," +
                                    std::to_string(ty) + ")");
                        return;
                    }
                    rotSkipUntil[ty * worldW + tx] = now + 5000;
                    runtime.Log("Rot: plant move failed to start for (" + std::to_string(tx) + "," +
                                std::to_string(ty) + ")");
                    rotNextAt = now + 150;
                    return;
                }
                case RotState::Recovery: {
                    if (now < rotNextAt) return;
                    if (inTarget(true)) {
                        rotEnterState(RotState::Sync, "world recovered");
                        return;
                    }
                    rotEnterState(RotState::Warp, "recover target world");
                    return;
                }
                case RotState::Idle: {
                    rotEnterState(RotState::Init, "idle -> initialize");
                    return;
                }
            }
        };

        auto geigerTick = [&](const BotAutomationConfig& cfg, const std::vector<int>& cantTake,
                              std::uint64_t now) {
            auto gMoveClear = [&]() {
                gMoveActive = false;
                gMoveUntil = 0;
                rotAction = RotAction::None;
                rotTpQueue.clear();
            };
            auto gMoveStart = [&](int tx, int ty) -> int {
                const int r = rotStartWalk(tx, ty, false, now);
                if (r != 1) return r;
                gMoveActive = true;
                gMoveUntil = now + 5000 + static_cast<std::uint64_t>(rotTpQueue.size()) * 50;
                return 1;
            };
            auto gMovePoll = [&]() -> int {
                if (!gMoveActive) return 0;
                if (now < rotTpNextMs) return 0;
                if (!rotTpQueue.empty()) {
                    auto p = rotTpQueue.front();
                    rotTpQueue.pop_front();
                    rotSendStateStep(p.first, p.second, p.first < localTileX);
                    rotTpNextMs = now + (rotTpQueue.empty() ? 120 : 15);
                    return 0;
                }
                if (now >= gMoveUntil) {
                    gMoveActive = false;
                    return -1;
                }
                gMoveActive = false;
                return 1;
            };
            if (!cfg.geigerEnabled || cfg.bfIdEnabled || cfg.ghostEnabled) {
                if (gPrevOn) {
                    gPrevOn = false;
                    if (!cfg.rotationEnabled && !cfg.plantEnabled && !cfg.harvestEnabled) {
                        gMoveClear();
                    } else {
                        gMoveActive = false;
                        gMoveUntil = 0;
                    }
                    gPhase = GeigerPhase::Decide;
                    gSearch.resetHunt();
                    gSearch.signalRefreshAttempts = 0;
                    gWarpSent = false;
                    gWarpTargetNorm.clear();
                    gWarpTries = 0;
                    gPendingDeposit = false;
                    gDropQueue.clear();
                    gDropItem = 0;
                    gDropSent = false;
                    gRechargeUntil = 0;
                    gSigValid = false;
                    gGreenValid = false;
                    gPickupWaiting = false;
                    gPickupSkip.clear();
                    gPickupEmptyScans = 0;
                    gPickupOffset = 0;
                    gPickupRetryAfter = 0;
                    gPickupEnteredAt = 0;
                    gPickupNextScan = 0;
                    gWorn = false;
                    gWearPending = false;
                    gRejoinWaitUntil = 0;
                    setModuleStatus("");
                }
                return;
            }
            auto gLog = [&](const std::string&) {};
            if (!gPrevOn) {
                gPrevOn = true;
                gPhase = GeigerPhase::Decide;
                gSearch.resetHunt();
                gSearch.signalRefreshAttempts = 0;
                gSigValid = false;
                gGreenValid = false;
                gWarpSent = false;
                gWarpTargetNorm.clear();
                gWarpTries = 0;
                gPendingDeposit = false;
                gDropQueue.clear();
                gDropItem = 0;
                gDropSent = false;
                gRechargeUntil = 0;
                gPickupWaiting = false;
                gPickupSkip.clear();
                gPickupEmptyScans = 0;
                gPickupOffset = 0;
                gPickupRetryAfter = 0;
                gPickupEnteredAt = 0;
                gPickupNextScan = 0;
                gWorn = false;
                gWearPending = false;
                gRejoinWaitUntil = 0;
                gLastSignalTs = 0;
                gLastWorld.clear();
                gHuntOffset = 0;
                setModuleStatus("Hunting");
                gLog("automation enabled");
            }
            if (cfg.geigerHuntWorlds != gHuntRaw) {
                gHuntRaw = cfg.geigerHuntWorlds;
                gHuntWorlds = GeigerParseWorlds(gHuntRaw);
            }
            if (cfg.geigerDepotWorlds != gDepotRaw) {
                gDepotRaw = cfg.geigerDepotWorlds;
                gDepotWorlds = GeigerParseWorlds(gDepotRaw);
            }
            if (cfg.geigerPickupWorlds != gPickupRaw) {
                gPickupRaw = cfg.geigerPickupWorlds;
                gPickupWorlds = GeigerParseWorlds(gPickupRaw);
                gPickupOffset = 0;
                gPickupEmptyScans = 0;
                gPickupRetryAfter = 0;
                gPickupNextScan = 0;
                gPickupEnteredAt = 0;
                gPickupSkip.clear();
            }
            if (!gPrizeBuilt) {
                gPrizeIds = GeigerBuildPrizeIds(kGeigerDropIds);
                gPrizeBuilt = true;
            }
            const int item = kGeigerItemId;
            const int rechargeMin = kGeigerRechargeMin;
            const int maxSteps = kGeigerMaxSteps;
            const int waitMs = kGeigerSignalWaitMs;
            const int settleMs = kGeigerSettleMs;
            const int pickupScanMs = kGeigerPickupScanMs;
            const int pickupEmptyLimit = kGeigerPickupEmptyScans;
            const std::string curWorldNorm = rotMainName(worldName);

            auto gTargetNorm = [&](const std::string& target) -> std::string {
                std::string w, id;
                rotSplitWorld(target, w, id);
                return NormalizeWorldName(w);
            };
            auto gPickWorld = [&](const std::vector<std::string>& list, std::size_t offset) -> std::string {
                if (list.empty()) return {};
                return list[offset % list.size()];
            };

            if (gMapPending) {
                gMapPending = false;
                gSigValid = false;
                gGreenValid = false;
                gSearch.resetHunt();
                gPhase = GeigerPhase::Decide;
                gMoveClear();
                gWarpSent = false;
                gWarpTargetNorm.clear();
                gWarpTries = 0;
                gWarpSince = 0;
                rotPendingWorld.clear();
                rotPendingId.clear();
                rotPendingSince = 0;
                gPickupEnteredAt = 0;
                gPickupNextScan = 0;
                gPickupWaiting = false;
                gPickupSkip.clear();
                gRejoinWaitUntil = 0;
            }
            if (!inWorld && curWorldNorm != "EXIT") return;
            if (curWorldNorm != gLastWorld) {
                gLastWorld = curWorldNorm;
                gMoveClear();
                gSearch.resetHunt();
                gPhase = GeigerPhase::Decide;
                gSigValid = false;
                gGreenValid = false;
                gWarpSent = false;
                gWarpTargetNorm.clear();
                gWarpTries = 0;
                rotPendingWorld.clear();
                rotPendingId.clear();
                rotPendingSince = 0;
                gPickupEnteredAt = 0;
                gPickupNextScan = 0;
                gPickupWaiting = false;
                gPickupSkip.clear();
                gPickupEmptyScans = 0;
                gPickupOffset = 0;
                gDropQueue.clear();
                gDropItem = 0;
                gDropSent = false;
                gWearPending = false;
            }
            if (now < gRejoinWaitUntil) return;

            auto gTravel = [&](const std::string& target, const char* tag) -> bool {
                if (Trim(target).empty()) return false;
                std::string w, id;
                rotSplitWorld(target, w, id);
                const std::string norm = NormalizeWorldName(w);
                if (norm.empty()) return false;
                if (inWorld && worldW > 0 && worldH > 0 && rotMainName(worldName) == norm) {
                    if (gWarpSent) {
                        gLog(std::string("arrived ") + worldName + " (" + tag + ")");
                        gWarpSent = false;
                        gWarpTargetNorm.clear();
                        rotPendingWorld.clear();
                        rotPendingId.clear();
                        rotPendingSince = 0;
                        gWarpTries = 0;
                    }
                    return false;
                }
                if (now < gWarpRetryAt) return true;
                if (!gWarpSent || rotPendingWorld.empty()) {
                    rotPendingWorld.clear();
                    rotPendingId.clear();
                    rotPendingSince = 0;
                    if (rotRequestWarpTo(target, "Geiger")) {
                        gWarpSent = true;
                        gWarpTargetNorm = norm;
                        gWarpSince = now;
                        gLog(std::string("warp ") + target + " (" + tag + ")");
                    }
                    return true;
                }
                if (now - gWarpSince > 8000) {
                    gLog(std::string("warp timeout ") + target);
                    rotPendingWorld.clear();
                    rotPendingId.clear();
                    rotPendingSince = 0;
                    gWarpSent = false;
                    ++gWarpTries;
                    if (gWarpTries >= 3) {
                        gWarpTries = 0;
                        gWarpRetryAt = now + 2000;
                    }
                }
                return true;
            };

            auto gRefreshHunt = [&]() {
                gMoveClear();
                gSearch.resetHunt();
                gPhase = GeigerPhase::Decide;
                gMeasureHasObs = false;
                if (gHuntWorlds.empty()) {
                    gSearch.signalRefreshAttempts = 0;
                    return;
                }
                const std::string target = gPickWorld(gHuntWorlds, gHuntOffset);
                rotPendingWorld.clear();
                rotPendingId.clear();
                rotPendingSince = 0;
                if (rotRequestWarpTo(target, "Geiger")) {
                    gWarpSent = true;
                    gWarpTargetNorm = gTargetNorm(target);
                    gWarpSince = now;
                    gLog("rejoin " + target);
                }
                gRejoinWaitUntil = now + 1800;
            };

            auto gDetectPrize = [&]() -> bool {
                if (invCount(item) < gBaseCharged || invCount(kGeigerDeadCounterId) > gBaseDead) {
                    return true;
                }
                for (int id : gPrizeIds) {
                    int base = 0;
                    auto it = gBaseInv.find(id);
                    if (it != gBaseInv.end()) base = it->second;
                    if (invCount(id) > base) return true;
                }
                return false;
            };
            auto gCollectNear = [&](bool any, int only1, int only2, float radiusTiles) -> int {
                if (!hasPos || drops.empty()) return 0;
                const float rPx = radiusTiles * 32.0f;
                int sent = 0;
                for (const auto& d : drops) {
                    if (!d.hasPos) continue;
                    if (pendingCollected.count(d.netId)) continue;
                    if (d.seenAt != 0 && now < d.seenAt + 250) continue;
                    if (any) {
                        if (cfg.antiTakeGems && d.itemId == 112) continue;
                        if (std::find(cantTake.begin(), cantTake.end(), d.itemId) != cantTake.end()) continue;
                    } else if (d.itemId != only1 && d.itemId != only2) {
                        continue;
                    }
                    if (std::fabs(posPx - d.px) > rPx || std::fabs(posPy - d.py) > rPx) continue;
                    GameUpdatePacket cp{};
                    cp.packetType = static_cast<std::uint8_t>(GamePacketType::ItemActivateObjectRequest);
                    cp.netId = 0xFFFFFFFFu;
                    cp.targetNetId = static_cast<std::int32_t>(d.netId);
                    cp.value = d.netId;
                    cp.vectorX = d.px;
                    cp.vectorY = d.py;
                    cp.intX = static_cast<int>(d.px / 32.0f);
                    cp.intY = static_cast<int>(d.py / 32.0f);
                    sendGame(cp);
                    pendingCollected[d.netId] = {d.itemId, d.amount, now + 1000};
                    ++sent;
                }
                if (sent > 0) {
                    gLog("collect sent " + std::to_string(sent));
                }
                return sent;
            };
            auto gOnPrize = [&]() {
                std::string gained;
                for (int id : gPrizeIds) {
                    int base = 0;
                    auto it = gBaseInv.find(id);
                    if (it != gBaseInv.end()) base = it->second;
                    int cur = invCount(id);
                    if (cur > base) {
                        if (!gained.empty()) gained += ", ";
                        gained += std::to_string(cur - base) + "x id " + std::to_string(id);
                    }
                }
                gLog("prize found" + (gained.empty() ? std::string() : (" loot: " + gained)));
                if (!Trim(cfg.geigerWebhook).empty()) {
                    std::string msg = "Geiger prize found" + (gained.empty() ? std::string() : (" | " + gained));
                    std::string esc;
                    for (char c : msg) {
                        if (c == '"' || c == '\\') { esc += '\\'; esc += c; }
                        else esc += c;
                    }
                    int st = 0;
                    std::string resp;
                    DiHttpRequest(Trim(cfg.geigerWebhook).c_str(), "POST",
                                  ("{\"content\":\"" + esc + "\"}").c_str(), &st, &resp);
                    runtime.Log("Geiger: webhook status=" + std::to_string(st));
                }
                if (gSigValid) gLastSignalTs = std::max(gLastSignalTs, gSigTs);
                gRechargeUntil = now + static_cast<std::uint64_t>(rechargeMin > 0 ? rechargeMin : 30) * 60000ULL;
                if (!gHuntWorlds.empty()) gHuntOffset = (gHuntOffset + 1) % gHuntWorlds.size();
                setModuleStatus("Depositing");
                gPendingDeposit = true;
                gWorn = false;
                gWearPending = false;
                gSearch.resetHunt();
                gSearch.signalRefreshAttempts = 0;
                gPhase = GeigerPhase::Decide;
                gMoveClear();
                gCollectNear(true, 0, 0, 5.0f);
            };
            auto gObserve = [&](const GeigerObs& obs) {
                gSearch.applyObs(obs);
                if (obs.has) {
                    gSearch.noSignalProbes = 0;
                    gSearch.signalRefreshAttempts = 0;
                } else if (++gSearch.noSignalProbes >= (gSearch.signalRefreshAttempts == 0 ? 2 : 3)) {
                    gLog("no geiger particles; refreshing hunt session");
                    if (!gHuntWorlds.empty()) {
                        if (gSearch.signalRefreshAttempts == 0) {
                            gSearch.signalRefreshAttempts = 1;
                        } else {
                            gSearch.signalRefreshAttempts = 2;
                            gWorn = false;
                        }
                        gRefreshHunt();
                    } else {
                        gSearch.resetHunt();
                        gPhase = GeigerPhase::Decide;
                    }
                }
            };
            auto gDropTick = [&](std::uint64_t t) -> bool {
                if (gDropItem == 0 && !gDropSent) {
                    while (!gDropQueue.empty() && invCount(gDropQueue.front()) <= 0) {
                        gDropQueue.erase(gDropQueue.begin());
                    }
                    if (gDropQueue.empty()) return false;
                    gDropItem = gDropQueue.front();
                    gDropQueue.erase(gDropQueue.begin());
                    gDropBefore = invCount(gDropItem);
                    gDropTries = 0;
                    gDropSent = false;
                    gDropNextAt = t + 100;
                    return true;
                }
                if (t < gDropNextAt) return true;
                if (!gDropSent) {
                    bool busy = false;
                    {
                        std::lock_guard<std::mutex> lk(runtime.mu);
                        busy = runtime.pendingDialog != BotPendingDialog::None;
                    }
                    if (busy) {
                        gDropNextAt = t + 100;
                        return true;
                    }
                    const int cnt = invCount(gDropItem);
                    if (cnt <= 0) {
                        gDropItem = 0;
                        gDropNextAt = t + 100;
                        return true;
                    }
                    if (gDropTries >= 3) {
                        gLog("deposit drop failed after 3 tries item=" + std::to_string(gDropItem));
                        gDropItem = 0;
                        gDropNextAt = t + 100;
                        return true;
                    }
                    {
                        std::lock_guard<std::mutex> lk(runtime.mu);
                        runtime.pendingDialog = BotPendingDialog::Drop;
                        runtime.pendingItemId = static_cast<std::uint32_t>(gDropItem);
                        runtime.pendingCount = static_cast<std::uint32_t>(cnt);
                    }
                    char body[256];
                    std::snprintf(body, sizeof(body), "action|drop\n|itemID|%d\n", gDropItem);
                    runtime.QueueText(2, body);
                    gDropBefore = cnt;
                    gDropSent = true;
                    gDropSentAt = t;
                    ++gDropTries;
                    gLog("deposit drop item=" + std::to_string(gDropItem) +
                         " count=" + std::to_string(cnt));
                    return true;
                }
                if (t - gDropSentAt < 800) return true;
                const int after = invCount(gDropItem);
                if (after < gDropBefore) {
                    gDropSent = false;
                    gDropNextAt = t + 100;
                    if (after <= 0) {
                        gLog("deposit confirmed item=" + std::to_string(gDropItem));
                        gDropItem = 0;
                    } else {
                        gDropTries = 0;
                    }
                    return true;
                }
                if (t - gDropSentAt > 1500) {
                    {
                        std::lock_guard<std::mutex> lk(runtime.mu);
                        if (runtime.pendingDialog == BotPendingDialog::Drop &&
                            runtime.pendingItemId == static_cast<std::uint32_t>(gDropItem)) {
                            runtime.pendingDialog = BotPendingDialog::None;
                        }
                    }
                    gDropSent = false;
                    gDropNextAt = t + 100;
                }
                return true;
            };

            if (gPhase == GeigerPhase::MoveProbe) {
                if (!gMoveActive) {
                    gSearch.penalize(gProbeTarget.x, gProbeTarget.y, 3);
                    gPhase = GeigerPhase::Decide;
                    return;
                }
                const int oc = gMovePoll();
                if (oc == 0) return;
                if (oc < 0) {
                    gMoveClear();
                    gSearch.penalize(gProbeTarget.x, gProbeTarget.y, 3);
                    gLog("probe move failed (" + std::to_string(gProbeTarget.x) + "," +
                         std::to_string(gProbeTarget.y) + ")");
                    gPhase = GeigerPhase::Decide;
                    return;
                }
                gMoveClear();
                if (localTileX != gProbeTarget.x || localTileY != gProbeTarget.y) {
                    gSearch.penalize(gProbeTarget.x, gProbeTarget.y, 3);
                    gLog("probe not reached (" + std::to_string(gProbeTarget.x) + "," +
                         std::to_string(gProbeTarget.y) + ")");
                    gPhase = GeigerPhase::Decide;
                    return;
                }
                ++gSearch.steps;
                gPhase = GeigerPhase::SettleProbe;
                gSettleUntil = now + static_cast<std::uint64_t>(settleMs);
                return;
            }
            if (gPhase == GeigerPhase::SettleProbe) {
                if (now < gSettleUntil) return;
                std::uint64_t baseline = gLastSignalTs;
                if (gSigValid) baseline = std::max(baseline, gSigTs);
                const bool close =
                    (gSearch.lastObsValid && gSearch.lastObs.has &&
                     (gSearch.lastObs.area == 2 || gSearch.lastObs.area == 4)) ||
                    gSearch.candidates.size() <= 8;
                gMeasureClose = close;
                gMeasureBaseline = baseline;
                gMeasureDeadline = now + (close ? 4400ULL : static_cast<std::uint64_t>(waitMs));
                gMeasureHasObs = false;
                gMeasureObs = GeigerObs{false, 0, gProbeTarget.x, gProbeTarget.y};
                gPhase = GeigerPhase::MeasureProbe;
                return;
            }
            if (gPhase == GeigerPhase::MeasureProbe) {
                if (gDetectPrize()) {
                    gCollectNear(true, 0, 0, 5.0f);
                    gOnPrize();
                    return;
                }
                if (gSigValid && gSigTs > gMeasureBaseline) {
                    gMeasureBaseline = gSigTs;
                    gLastSignalTs = std::max(gLastSignalTs, gSigTs);
                    if (gSigArea == 3) {
                        gCollectNear(true, 0, 0, 5.0f);
                        gOnPrize();
                        return;
                    }
                    gMeasureObs = GeigerObs{true, gSigArea, gSigX, gSigY};
                    gMeasureHasObs = true;
                    if (!gMeasureClose) {
                        gObserve(gMeasureObs);
                        gPhase = GeigerPhase::Decide;
                        return;
                    }
                }
                if (now >= gMeasureDeadline) {
                    const GeigerObs obs = gMeasureHasObs
                                              ? gMeasureObs
                                              : GeigerObs{false, 0, gProbeTarget.x, gProbeTarget.y};
                    gObserve(obs);
                    if ((obs.has && (obs.area == 2 || obs.area == 4)) ||
                        gSearch.candidates.size() == 1) {
                        gCollectNear(true, 0, 0, 5.0f);
                    }
                    gPhase = GeigerPhase::Decide;
                }
                return;
            }

            if (now < gRechargeUntil) {
                if (gPendingDeposit) {
                    std::vector<int> plan;
                    for (int id : gPrizeIds) {
                        if (id == item || id == kGeigerDeadCounterId) continue;
                        if (invCount(id) > 0) plan.push_back(id);
                    }
                    if (plan.empty()) {
                        gPendingDeposit = false;
                        gDropQueue.clear();
                        gDropItem = 0;
                        gDropSent = false;
                    } else if (gDepotWorlds.empty()) {
                        gLog("prize deposit skipped: no depot configured");
                        gPendingDeposit = false;
                    } else {
                        const std::string target = gPickWorld(gDepotWorlds, 0);
                        if (gTravel(target, "depot")) return;
                        if (gDropQueue.empty() && gDropItem == 0 && !gDropSent) {
                            gDropQueue = plan;
                            gLog("depositing " + std::to_string(plan.size()) + " prize stacks");
                        }
                        if (gDropTick(now)) return;
                        gPendingDeposit = false;
                        setModuleStatus("Hunting");
                        gLog("prize deposit done");
                    }
                }
                if (!gPendingDeposit && !gHuntWorlds.empty()) {
                    const std::string hunt = gPickWorld(gHuntWorlds, gHuntOffset);
                    if (gTravel(hunt, "hunt-recharge")) return;
                }
                return;
            }
            gPendingDeposit = false;

            const int charged = invCount(item);
            const int dead = invCount(kGeigerDeadCounterId);
            if (charged <= 0) {
                gSearch.resetHunt();
                gPhase = GeigerPhase::Decide;
                gMoveClear();
                if (dead > 0) {
                    if (!gHuntWorlds.empty()) {
                        const std::string hunt = gPickWorld(gHuntWorlds, gHuntOffset);
                        if (gTravel(hunt, "wait-charge")) return;
                    }
                    if (now >= gLogNextAt) {
                        gLogNextAt = now + 3000;
                        gLog("holding dead counter, waiting for charge");
                    }
                    return;
                }
                if (gPickupWorlds.empty()) {
                    if (now >= gLogNextAt) {
                        gLogNextAt = now + 3000;
                        gLog("no charged geiger and no pickup world configured");
                    }
                    return;
                }
                if (now < gPickupRetryAfter) return;
                const std::string target = gPickWorld(gPickupWorlds, gPickupOffset);
                if (gTravel(target, "pickup")) {
                    gPickupEnteredAt = 0;
                    gPickupWaiting = false;
                    return;
                }
                if (gPickupEnteredAt == 0) {
                    gPickupEnteredAt = now;
                    gPickupNextScan = now + 800;
                }
                if (now < gPickupEnteredAt + 800) return;
                if (gPickupWaiting) {
                    const int total = invCount(item) + invCount(kGeigerDeadCounterId);
                    if (total > gPickupTotalBefore) {
                        gLog("pickup counter collected");
                        gPickupWaiting = false;
                        gPickupSkip.clear();
                        gPickupEmptyScans = 0;
                        gPickupOffset = 0;
                        gPickupNextScan = 0;
                        gPickupEnteredAt = 0;
                        return;
                    }
                    if (now - gPickupSentAt > 1500) {
                        gPickupWaiting = false;
                        gPickupNextScan = now + 300;
                    }
                    return;
                }
                if (gMoveActive) {
                    const int oc = gMovePoll();
                    if (oc == 0) return;
                    if (oc < 0) {
                        gMoveClear();
                        gPickupNextScan = now + 300;
                        return;
                    }
                }
                const BotDrop* targetDrop = nullptr;
                float bestKey = 1e30f;
                for (const auto& d : drops) {
                    if (!d.hasPos) continue;
                    if (d.itemId != item && d.itemId != kGeigerDeadCounterId) continue;
                    if (pendingCollected.count(d.netId)) continue;
                    if (gPickupSkip.count(d.netId)) continue;
                    if (d.seenAt != 0 && now < d.seenAt + 250) continue;
                    const float dx = std::fabs(posPx - d.px);
                    const float dy = std::fabs(posPy - d.py);
                    const float dist = std::max(dx, dy) / 32.0f;
                    const float key = (d.itemId == item ? 0.0f : 1000000.0f) + dist;
                    if (key < bestKey) {
                        bestKey = key;
                        targetDrop = &d;
                    }
                }
                if (!targetDrop) {
                    if (now < gPickupNextScan) return;
                    gPickupNextScan = now + static_cast<std::uint64_t>(pickupScanMs);
                    ++gPickupEmptyScans;
                    gLog("no counter object in pickup (" + std::to_string(gPickupEmptyScans) +
                         "/" + std::to_string(pickupEmptyLimit) + ")");
                    if (gPickupEmptyScans >= pickupEmptyLimit) {
                        gPickupEmptyScans = 0;
                        ++gPickupOffset;
                        gPickupRetryAfter = now + 5000;
                        gPickupSkip.clear();
                        gPickupEnteredAt = 0;
                        gPickupNextScan = 0;
                        gLog("pickup depot exhausted, trying next depot shortly");
                    }
                    return;
                }
                const float dx = std::fabs(posPx - targetDrop->px);
                const float dy = std::fabs(posPy - targetDrop->py);
                const float dist = std::max(dx, dy) / 32.0f;
                if (dist > 5.0f) {
                    int standX = -1, standY = -1;
                    if (!rotFindDestination(targetDrop->x, targetDrop->y, standX, standY)) {
                        gPickupSkip.insert(targetDrop->netId);
                        gLog("pickup object unreachable uid=" + std::to_string(targetDrop->netId));
                        return;
                    }
                    if (localTileX == standX && localTileY == standY) return;
                    if (!gMoveActive) {
                        const int r = gMoveStart(standX, standY);
                        if (r == 1) return;
                        if (r == 0) return;
                        gPickupSkip.insert(targetDrop->netId);
                        gLog("pickup move failed uid=" + std::to_string(targetDrop->netId));
                    }
                    return;
                }
                GameUpdatePacket cp{};
                cp.packetType = static_cast<std::uint8_t>(GamePacketType::ItemActivateObjectRequest);
                cp.netId = 0xFFFFFFFFu;
                cp.targetNetId = static_cast<std::int32_t>(targetDrop->netId);
                cp.value = targetDrop->netId;
                cp.vectorX = targetDrop->px;
                cp.vectorY = targetDrop->py;
                cp.intX = targetDrop->x;
                cp.intY = targetDrop->y;
                sendGame(cp);
                pendingCollected[targetDrop->netId] = {targetDrop->itemId, targetDrop->amount, now + 1000};
                gPickupTotalBefore = invCount(item) + invCount(kGeigerDeadCounterId);
                gPickupSentAt = now;
                gPickupWaiting = true;
                gLog("pickup counter item=" + std::to_string(targetDrop->itemId) +
                     " uid=" + std::to_string(targetDrop->netId));
                return;
            }

            if (!gHuntWorlds.empty()) {
                const std::string hunt = gPickWorld(gHuntWorlds, gHuntOffset);
                if (gTravel(hunt, "hunt")) return;
            }
            if (!inWorld || worldW <= 0 || worldH <= 0) return;

            if (!gWorn) {
                if (gWearPending) {
                    if (now < gWearAt) return;
                    gWearPending = false;
                }
                GameUpdatePacket wp{};
                wp.packetType = static_cast<std::uint8_t>(GamePacketType::ItemActivateRequest);
                wp.value = static_cast<std::uint32_t>(item);
                sendGame(wp);
                gWorn = true;
                gWearPending = true;
                gWearAt = now + 700;
                gLog("wear charged Geiger Counter");
                return;
            }

            if (!gSearch.active) {
                gSearch.resetCandidates(worldW, worldH, kGeigerMinY, kGeigerMaxY, kGeigerWorldWidth);
                gBaseCharged = charged;
                gBaseDead = dead;
                gBaseInv = inventoryCounts;
                gSearch.steps = 0;
                gSearch.active = true;
                gSearch.noSignalProbes = 0;
                if (gSigValid && gSigTs > gLastSignalTs) {
                    gLastSignalTs = gSigTs;
                    if (gSigArea == 3) {
                        gOnPrize();
                        return;
                    }
                    gSearch.applyObs(GeigerObs{true, gSigArea, gSigX, gSigY});
                }
                if (gDetectPrize()) {
                    gOnPrize();
                    return;
                }
                return;
            }
            if (gSearch.steps >= maxSteps) {
                gLog("probe budget reached, resetting hunt");
                gSearch.resetHunt();
                gPhase = GeigerPhase::Decide;
                return;
            }
            if (gSearch.candidates.empty()) {
                gSearch.resetCandidates(worldW, worldH, kGeigerMinY, kGeigerMaxY, kGeigerWorldWidth);
                return;
            }
            const GeigerPoint target = gSearch.chooseProbe();
            gProbeTarget = target;
            int standX = -1, standY = -1;
            if (!rotFindDestination(target.x, target.y, standX, standY) ||
                standX != target.x || standY != target.y) {
                gSearch.penalize(target.x, target.y, 3);
                if (now >= gLogNextAt) {
                    gLogNextAt = now + 3000;
                    gLog("probe unreachable at (" + std::to_string(target.x) + "," +
                         std::to_string(target.y) + ")");
                }
                return;
            }
            if (localTileX == target.x && localTileY == target.y) {
                gPhase = GeigerPhase::SettleProbe;
                gSettleUntil = now + static_cast<std::uint64_t>(settleMs);
                return;
            }
            const int r = gMoveStart(target.x, target.y);
            if (r == 1) {
                gPhase = GeigerPhase::MoveProbe;
                gLog("probe -> (" + std::to_string(target.x) + "," + std::to_string(target.y) + ")");
                return;
            }
            gSearch.penalize(target.x, target.y, 3);
            if (now >= gLogNextAt) {
                gLogNextAt = now + 3000;
                gLog("probe move failed at (" + std::to_string(target.x) + "," +
                     std::to_string(target.y) + ")");
            }
        };

        auto ghostTick = [&](const BotAutomationConfig& cfg, const std::vector<int>& cantTake, std::uint64_t now) {            auto hMoveClear = [&]() {
                hMoveActive = false;
                hMoveUntil = 0;
                rotAction = RotAction::None;
                rotTpQueue.clear();
            };
            auto hMoveStart = [&](int tx, int ty) -> int {
                const int r = rotStartWalk(tx, ty, false, now);
                if (r != 1) return r;
                hMoveActive = true;
                hMoveUntil = now + 5000 + static_cast<std::uint64_t>(rotTpQueue.size()) * 50;
                return 1;
            };
            auto hMovePoll = [&]() -> int {
                if (!hMoveActive) return 0;
                if (now < rotTpNextMs) return 0;
                if (!rotTpQueue.empty()) {
                    auto p = rotTpQueue.front();
                    rotTpQueue.pop_front();
                    rotSendStateStep(p.first, p.second, p.first < localTileX);
                    rotTpNextMs = now + (rotTpQueue.empty() ? 120 : 15);
                    return 0;
                }
                if (now >= hMoveUntil) {
                    hMoveActive = false;
                    return -1;
                }
                hMoveActive = false;
                return 1;
            };
            const bool active = cfg.ghostEnabled && !cfg.bfIdEnabled;
            if (!active) {
                if (hPrevOn) {
                    hPrevOn = false;
                    if (!cfg.rotationEnabled && !cfg.plantEnabled && !cfg.harvestEnabled) {
                        hMoveClear();
                    } else {
                        hMoveActive = false;
                        hMoveUntil = 0;
                    }
                    hPhase = GhostPhase::Idle;
                    hNpcId = 0;
                    hNextAt = 0;
                    hRewardBefore = 0;
                    hDone.clear();
                    hMapPending = false;
                    hLastWorld.clear();
                    hStoring = false;
                    hTakingJar = false;
                    hWarpSent = false;
                    hWarpRetryAt = 0;
                    hDropQueue.clear();
                    hDropItem = 0;
                    hDropSent = false;
                }
                return;
            }
            auto hLog = [&](const std::string& msg) { runtime.Log("Ghost: " + msg); };
            if (!hPrevOn) {
                hPrevOn = true;
                hPhase = GhostPhase::Idle;
                hNpcId = 0;
                hTargetX = hTargetY = 0;
                hNextAt = 0;
                hMoveActive = false;
                hMoveUntil = 0;
                hRewardBefore = 0;
                hPunchStartAt = 0;
                hDone.clear();
                hMapPending = false;
                hLastWorld.clear();
                hStoring = false;
                hWarpSent = false;
                hWarpRetryAt = 0;
                hStorageWarnAt = 0;
                hDropQueue.clear();
                hDropItem = 0;
                hDropSent = false;
                hNpcSig = "<reset>";
                hLog("automation enabled");
            }
            const int trapId = kGhostTrapItemId;
            const int rewardId = kGhostRewardItemId;
            const int offsetY = kGhostPlaceOffsetY;
            const int moveDelay = kGhostMoveDelayMs;
            const int punchDelay = kGhostPunchDelayMs;
            const int placeDelay = kGhostPlaceDelayMs;

            if (hMapPending) {
                hMapPending = false;
                hMoveClear();
                hPhase = GhostPhase::Idle;
                hNpcId = 0;
                hNextAt = 0;
                hRewardBefore = 0;
                hDone.clear();
                hDropQueue.clear();
                hDropItem = 0;
                hDropSent = false;
                hDropTries = 0;
                hDropNextAt = 0;
            }
            if (!inWorld || worldW <= 0 || worldH <= 0 || !hasPos) return;
            const std::string curWorld = rotMainName(worldName);
            if (curWorld != hLastWorld) {
                hLastWorld = curWorld;
                hMoveClear();
                hPhase = GhostPhase::Idle;
                hNpcId = 0;
                hNextAt = 0;
                hRewardBefore = 0;
                hDone.clear();
                hNpcSig = "<reset>";
                if (!hStoring) {
                    hDropQueue.clear();
                    hDropItem = 0;
                    hDropSent = false;
                }
            }
            if (!hStoring) rotationAutoCollect(cfg, cantTake, now, false, 0, true);
            for (auto it = hDone.begin(); it != hDone.end();) {
                if (now >= it->second) it = hDone.erase(it);
                else ++it;
            }

            auto hWorldTarget = [&](const std::string& raw) -> std::string {
                auto list = GeigerParseWorlds(raw);
                return list.empty() ? std::string() : list[0];
            };
            auto hTravel = [&](const std::string& target, const char* tag) -> bool {
                if (Trim(target).empty()) return false;
                const std::string norm = rotMainName(target);
                if (norm.empty()) return false;
                if (inWorld && worldW > 0 && worldH > 0 && rotMainName(worldName) == norm) {
                    if (hWarpSent) {
                        hLog(std::string("arrived ") + worldName + " (" + tag + ")");
                        hWarpSent = false;
                        rotPendingWorld.clear();
                        rotPendingId.clear();
                        rotPendingSince = 0;
                        hWarpTries = 0;
                        hWarpRetryAt = 0;
                    }
                    return false;
                }
                if (now < hWarpRetryAt) return true;
                if (!hWarpSent || rotPendingWorld.empty()) {
                    rotPendingWorld.clear();
                    rotPendingId.clear();
                    rotPendingSince = 0;
                    if (rotRequestWarpTo(target, "Ghost")) {
                        hWarpSent = true;
                        hWarpSince = now;
                        hLog(std::string("warp ") + target + " (" + tag + ")");
                    }
                    return true;
                }
                if (now - hWarpSince > 8000) {
                    hLog(std::string("warp timeout ") + target);
                    rotPendingWorld.clear();
                    rotPendingId.clear();
                    rotPendingSince = 0;
                    hWarpSent = false;
                    ++hWarpTries;
                    if (hWarpTries >= 3) {
                        hWarpTries = 0;
                        hWarpRetryAt = now + 2000;
                    }
                }
                return true;
            };
            auto hDropTick = [&](std::uint64_t t) -> bool {
                if (hDropItem == 0 && !hDropSent) {
                    while (!hDropQueue.empty() && invCount(hDropQueue.front().first) <= 0) {
                        hDropQueue.erase(hDropQueue.begin());
                    }
                    if (hDropQueue.empty()) return false;
                    auto cur = hDropQueue.front();
                    hDropQueue.erase(hDropQueue.begin());
                    hDropItem = cur.first;
                    hDropAll = cur.second < 0;
                    const int have = invCount(hDropItem);
                    hDropWant = hDropAll ? have : std::min(cur.second, have);
                    hDropTries = 0;
                    hDropSent = false;
                    hDropNextAt = t + 100;
                    if (hDropWant <= 0) {
                        hDropItem = 0;
                        return true;
                    }
                    return true;
                }
                if (t < hDropNextAt) return true;
                if (!hDropSent) {
                    bool busy = false;
                    {
                        std::lock_guard<std::mutex> lk(runtime.mu);
                        busy = runtime.pendingDialog != BotPendingDialog::None;
                    }
                    if (busy) {
                        hDropNextAt = t + 100;
                        return true;
                    }
                    const int have = invCount(hDropItem);
                    if (have <= 0) {
                        hDropItem = 0;
                        hDropNextAt = t + 100;
                        return true;
                    }
                    if (hDropTries >= 3) {
                        hLog("storage drop failed after 3 tries item=" + std::to_string(hDropItem));
                        hDropItem = 0;
                        hDropNextAt = t + 100;
                        return true;
                    }
                    const int cnt = hDropAll ? have : std::min(hDropWant, have);
                    {
                        std::lock_guard<std::mutex> lk(runtime.mu);
                        runtime.pendingDialog = BotPendingDialog::Drop;
                        runtime.pendingItemId = static_cast<std::uint32_t>(hDropItem);
                        runtime.pendingCount = static_cast<std::uint32_t>(cnt);
                    }
                    char body[160];
                    std::snprintf(body, sizeof(body), "action|drop\n|itemID|%d\n", hDropItem);
                    runtime.QueueText(2, body);
                    hDropBefore = have;
                    hDropSent = true;
                    hDropSentAt = t;
                    ++hDropTries;
                    hDropNextAt = t + 100;
                    hLog("storage drop item=" + std::to_string(hDropItem) + " count=" + std::to_string(cnt));
                    return true;
                }
                if (t - hDropSentAt < 800) return true;
                const int after = invCount(hDropItem);
                if (after < hDropBefore) {
                    hDropSent = false;
                    hDropNextAt = t + 100;
                    if (hDropAll && after > 0) {
                        hDropQueue.insert(hDropQueue.begin(), {hDropItem, -1});
                    } else {
                        hLog("storage drop confirmed item=" + std::to_string(hDropItem));
                    }
                    hDropItem = 0;
                    return true;
                }
                if (t - hDropSentAt > 1500) {
                    {
                        std::lock_guard<std::mutex> lk(runtime.mu);
                        if (runtime.pendingDialog == BotPendingDialog::Drop &&
                            runtime.pendingItemId == static_cast<std::uint32_t>(hDropItem)) {
                            runtime.pendingDialog = BotPendingDialog::None;
                        }
                    }
                    hDropSent = false;
                    hDropNextAt = t + 100;
                }
                return true;
            };

            if (!hStoring && !Trim(cfg.ghostJarWorld).empty() && invCount(trapId) <= 0) {
                if (!hTakingJar) {
                    hTakingJar = true;
                    hJarSince = now;
                    hPhase = GhostPhase::Idle;
                    hNpcId = 0;
                    hRewardBefore = 0;
                    hLog("no ghost jar, going ghost jar world");
                }
                const std::string jarTarget = hWorldTarget(cfg.ghostJarWorld);
                if (jarTarget.empty()) {
                    hLog("ghost jar world invalid");
                    hTakingJar = false;
                    return;
                }
                if (hTravel(jarTarget, "jar")) return;
                if (!inWorld || worldW <= 0 || worldH <= 0) return;
                if (invCount(trapId) > 0) {
                    hTakingJar = false;
                    hLog("ghost jar acquired=" + std::to_string(invCount(trapId)));
                    return;
                }
                const BotDrop* jarDrop = nullptr;
                float jarBest = 1e30f;
                for (const auto& d : drops) {
                    if (!d.hasPos || d.itemId != trapId) continue;
                    if (pendingCollected.count(d.netId)) continue;
                    float ddx = std::fabs(posPx - d.px);
                    float ddy = std::fabs(posPy - d.py);
                    float dist = std::max(ddx, ddy) / 32.0f;
                    if (dist < jarBest) { jarBest = dist; jarDrop = &d; }
                }
                if (jarDrop && jarBest > 5.0f) {
                    int jtX = static_cast<int>(jarDrop->px / 32.0f);
                    int jtY = static_cast<int>(jarDrop->py / 32.0f);
                    int jsX = -1, jsY = -1;
                    if (rotFindDestination(jtX, jtY, jsX, jsY) &&
                        !(localTileX == jsX && localTileY == jsY)) {
                        if (!hMoveActive) {
                            int jr = hMoveStart(jsX, jsY);
                            if (jr == 1) { hMovePoll(); return; }
                            if (jr == 0) return;
                        } else {
                            hMovePoll();
                            return;
                        }
                    }
                }
                rotationAutoCollect(cfg, cantTake, now, true, trapId);
                if (now - hJarSince > 20000 && now - hJarSince < 20300) {
                    hLog("waiting ghost jar drops in " + worldName);
                }
                return;
            }
            if (!hStoring && hTakingJar && invCount(trapId) > 0) {
                hTakingJar = false;
                hLog("ghost jar acquired=" + std::to_string(invCount(trapId)));
            }
            if (!hStoring && invCount(rewardId) > kGhostRewardLimit) {
                const std::string storage = hWorldTarget(cfg.ghostStorageWorld);
                if (storage.empty()) {
                    if (now >= hStorageWarnAt) {
                        hStorageWarnAt = now + 5000;
                        hLog("reward >" + std::to_string(kGhostRewardLimit) + " but storage world empty");
                    }
                } else {
                    hStoring = true;
                    hDropQueue.clear();
                    hDropItem = 0;
                    hDropSent = false;
                    hPhase = GhostPhase::Idle;
                    hNpcId = 0;
                    hRewardBefore = 0;
                    hLog("reward >" + std::to_string(kGhostRewardLimit) + ", going storage");
                }
            }
            if (hStoring) {
                const std::string storage = hWorldTarget(cfg.ghostStorageWorld);
                if (storage.empty()) {
                    hStoring = false;
                    hDropQueue.clear();
                    hLog("storage world empty, resume ghost");
                    return;
                }
                if (hTravel(storage, "storage")) return;
                if (!inWorld || worldW <= 0 || worldH <= 0) return;
                if (hDropQueue.empty() && hDropItem == 0 && !hDropSent) {
                    if (invCount(rewardId) > 0) hDropQueue.push_back({rewardId, -1});
                    if (invCount(trapId) > 0) hDropQueue.push_back({trapId, -1});
                    if (invCount(kGhostTrapSeedItemId) > 0) hDropQueue.push_back({kGhostTrapSeedItemId, 1});
                    if (hDropQueue.empty()) {
                        hStoring = false;
                        return;
                    }
                    hLog("storage dropping reward/trap/seed");
                }
                if (hDropTick(now)) return;
                hStoring = false;
                hLog("storage drop done");
                return;
            }
            {
                auto ghostWorlds = GeigerParseWorlds(cfg.ghostWorld);
                if (hWorldIdx >= ghostWorlds.size()) hWorldIdx = 0;
                const std::string ghostTarget = ghostWorlds.empty() ? std::string()
                                                                    : ghostWorlds[hWorldIdx];
                if (!ghostTarget.empty() && hTravel(ghostTarget, "ghost")) return;
            }
            std::vector<BotNpcInfo> npcs;
            {
                std::lock_guard<std::mutex> lk(runtime.mu);
                npcs = runtime.npcs;
            }
            const std::uint32_t nowMask = static_cast<std::uint32_t>(now & 0x7FFFFFFFULL);
            auto hFresh = [&](const BotNpcInfo& n) -> bool {
                if (n.lastUpdate == 0) return true;
                return static_cast<std::uint32_t>(nowMask - static_cast<std::uint32_t>(n.lastUpdate)) <= 15000u;
            };
            std::string sig;
            for (const auto& n : npcs) {
                if (!sig.empty()) sig += ",";
                sig += std::to_string(n.id) + ":" + std::to_string(n.type) + "@" +
                       std::to_string(n.targetX / 32) + "," + std::to_string(n.targetY / 32);
            }
            if (sig != hNpcSig) {
                hNpcSig = sig;
                hLog("npcs " + std::to_string(npcs.size()) + " [" + sig + "]");
            }
            auto hFind = [&]() -> const BotNpcInfo* {
                const BotNpcInfo* best = nullptr;
                for (const auto& n : npcs) {
                    if (n.id <= 0 || !hFresh(n)) continue;
                    auto dit = hDone.find(n.id);
                    if (dit != hDone.end() && now < dit->second) continue;
                    if (n.type == kGhostNpcType) return &n;
                    if (!best || n.id < best->id) best = &n;
                }
                return best;
            };
            auto hFindById = [&](int id) -> const BotNpcInfo* {
                for (const auto& n : npcs) {
                    if (n.id == id) return &n;
                }
                return nullptr;
            };
            auto hPunch = [&](int tx, int ty) {
                GameUpdatePacket tp{};
                tp.packetType = static_cast<std::uint8_t>(GamePacketType::TileChangeRequest);
                tp.netId = 0xFFFFFFFFu;
                tp.value = 18;
                tp.vectorX = posPx;
                tp.vectorY = posPy;
                tp.intX = tx;
                tp.intY = ty;
                if (tx - localTileX < 0) tp.flags = 16u;
                sendGame(tp);
            };
            auto hPlace = [&](int tx, int ty, int itemId) {
                GameUpdatePacket tp{};
                tp.packetType = static_cast<std::uint8_t>(GamePacketType::TileChangeRequest);
                tp.netId = 0xFFFFFFFFu;
                tp.value = static_cast<std::uint32_t>(itemId);
                tp.vectorX = posPx;
                tp.vectorY = posPy;
                tp.intX = tx;
                tp.intY = ty;
                tp.flags = 0;
                sendGame(tp);
            };

            if (hPhase == GhostPhase::Move) {
                const int oc = hMovePoll();
                if (oc == 0) return;
                if (oc < 0) {
                    hMoveClear();
                    hLog("move to ghost failed");
                    hDone[hNpcId] = now + 2000;
                    hNpcId = 0;
                    hPhase = GhostPhase::Idle;
                    return;
                }
                hMoveClear();
                hPhase = GhostPhase::MoveWait;
                hNextAt = now + static_cast<std::uint64_t>(moveDelay);
                return;
            }
            if (hPhase == GhostPhase::MoveWait) {
                if (now < hNextAt) return;
                hPhase = GhostPhase::PunchBefore;
                hNextAt = now;
                return;
            }
            if (hPhase == GhostPhase::PunchBefore) {
                if (now < hNextAt) return;
                const BotNpcInfo* npc = hFindById(hNpcId);
                if (!npc || !hFresh(*npc)) {
                    hLog("npc gone before trap");
                    hDone[hNpcId] = now + 2000;
                    hNpcId = 0;
                    hPhase = GhostPhase::Idle;
                    return;
                }
                const int curX = npc->currentX / 32;
                const int curY = npc->currentY / 32;
                const int tx = npc->targetX / 32;
                const int ty = npc->targetY / 32;
                hTargetX = tx;
                hTargetY = ty;
                const bool stillFar = (curX != localTileX) && (curY != localTileY);
                if (!stillFar) {
                    const int px = localTileX;
                    const int py = localTileY + offsetY;
                    if (px < 0 || py < 0 || px >= worldW || py >= worldH) {
                        hLog("place out of bounds");
                        hDone[hNpcId] = now + 2000;
                        hNpcId = 0;
                        hPhase = GhostPhase::Idle;
                        return;
                    }
                    hPlace(px, py, trapId);
                    hLog("place trap id=" + std::to_string(trapId) + " at (" +
                         std::to_string(px) + "," + std::to_string(py) + ")");
                    hPhase = GhostPhase::PlaceWait;
                    hNextAt = now + static_cast<std::uint64_t>(placeDelay);
                    return;
                }
                hPunch(tx, ty);
                hLog("punch target (" + std::to_string(tx) + "," + std::to_string(ty) +
                     ") before trap");
                hNextAt = now + static_cast<std::uint64_t>(punchDelay);
                return;
            }
            if (hPhase == GhostPhase::PlaceWait) {
                if (now < hNextAt) return;
                hRewardBefore = invCount(rewardId);
                hPunchStartAt = now;
                hPhase = GhostPhase::PunchAfter;
                hNextAt = now;
                return;
            }
            if (hPhase == GhostPhase::PunchAfter) {
                const int rewardNow = invCount(rewardId);
                if (rewardNow != hRewardBefore) {
                    hLog("ghost captured, item " + std::to_string(rewardId) + " " +
                         std::to_string(hRewardBefore) + " -> " + std::to_string(rewardNow));
                    hDone[hNpcId] = now + 300000;
                    hNpcId = 0;
                    hPhase = GhostPhase::Idle;
                    return;
                }
                if (now - hPunchStartAt > 60000) {
                    hLog("ghost capture timeout");
                    hDone[hNpcId] = now + 5000;
                    hNpcId = 0;
                    hPhase = GhostPhase::Idle;
                    return;
                }
                if (now < hNextAt) return;
                const BotNpcInfo* npc = hFindById(hNpcId);
                if (npc) {
                    hTargetX = npc->targetX / 32;
                    hTargetY = npc->targetY / 32;
                }
                hPunch(hTargetX, hTargetY);
                hNextAt = now + static_cast<std::uint64_t>(punchDelay);
                return;
            }

            const BotNpcInfo* npc = hFind();
            if (!npc) {
                if (hNoNpcSince == 0) hNoNpcSince = now;
                auto ghostWorlds = GeigerParseWorlds(cfg.ghostWorld);
                if (ghostWorlds.size() > 1 && now - hNoNpcSince > 6000) {
                    hWorldIdx = (hWorldIdx + 1) % ghostWorlds.size();
                    hNoNpcSince = 0;
                    hDone.clear();
                    hNpcSig = "<reset>";
                    hNpcId = 0;
                    hPhase = GhostPhase::Idle;
                    hLog("no npc, next ghost world " + ghostWorlds[hWorldIdx]);
                }
                return;
            }
            hNoNpcSince = now;
            const int tx = npc->targetX / 32;
            const int ty = npc->targetY / 32;
            if (tx < 0 || ty < 0 || tx >= worldW || ty >= worldH) return;
            hNpcId = npc->id;
            hTargetX = tx;
            hTargetY = ty;
            hLog("target npc id=" + std::to_string(npc->id) + " type=" +
                 std::to_string(npc->type) + " cur=(" + std::to_string(npc->currentX / 32) +
                 "," + std::to_string(npc->currentY / 32) + ") target=(" +
                 std::to_string(tx) + "," + std::to_string(ty) + ")");
            if (localTileX == tx && localTileY == ty) {
                hPhase = GhostPhase::MoveWait;
                hNextAt = now + static_cast<std::uint64_t>(moveDelay);
                return;
            }
            int standX = -1, standY = -1;
            if (!rotFindDestination(tx, ty, standX, standY)) {
                hDone[hNpcId] = now + 2000;
                hLog("ghost target unreachable");
                hNpcId = 0;
                return;
            }
            if (localTileX == standX && localTileY == standY) {
                hPhase = GhostPhase::MoveWait;
                hNextAt = now + static_cast<std::uint64_t>(moveDelay);
                return;
            }
            const int r = hMoveStart(standX, standY);
            if (r == 1) {
                hPhase = GhostPhase::Move;
                return;
            }
            hDone[hNpcId] = now + 2000;
            hLog("ghost move failed");
            hNpcId = 0;
        };

        if (leg == 0) runtime.SetWorld("", false);

        while (!runtime.stopRequested.load()) {
            ENetEvent ev{};
            int serviceResult = client.Service(ev, 20);
            if (serviceResult < 0) {
                runtime.Log("ENet service error");
                break;
            }
            if (serviceResult > 0) {
                if (ev.type == ENET_EVENT_TYPE_CONNECT) {
                    peer = ev.peer;
                    enet_peer_timeout(peer, 0, 12000, 30000);
                    runtime.Log(std::string(leg == 0 ? "Gateway connected: " : "World server connected: ") +
                                connectHost + ":" + std::to_string(connectPort));
                    runtime.SetStatus(leg == 0 ? "Gateway connected - waiting ServerHello"
                                               : "World server connected - waiting ServerHello");
                } else if (ev.type == ENET_EVENT_TYPE_DISCONNECT) {
                    runtime.Log("Disconnected (code=" + std::to_string(ev.data) + ")");
                    peer = nullptr;
                    break;
                } else if (ev.type == ENET_EVENT_TYPE_RECEIVE) {
                    std::vector<std::uint8_t> raw(ev.packet->data, ev.packet->data + ev.packet->dataLength);
                    enet_packet_destroy(ev.packet);
                    auto parsed = IncomingPacket::Parse(raw);
                    if (!parsed) {
                        runtime.Log("Unparsed packet (" + std::to_string(raw.size()) + " bytes)");
                        dbgWrite(6, "[S] Raw unparsed len=" + std::to_string(raw.size()));
                        continue;
                    }
                    if (parsed->type == IncomingPacket::Type::Track) {
                        dbgWrite(3, "[S] Track msgType=" + std::to_string(parsed->msgType) +
                                        " len=" + std::to_string(parsed->data.size()) + " text=" +
                                        OneLine(parsed->text, 160));
                    } else if (parsed->type != IncomingPacket::Type::GameUpdate) {
                        const char* kind = parsed->type == IncomingPacket::Type::ServerHello ? "ServerHello" :
                                           parsed->type == IncomingPacket::Type::Text ? "Text" :
                                           parsed->type == IncomingPacket::Type::GameMessage ? "GameMessage" :
                                           parsed->type == IncomingPacket::Type::ClientLogRequest ? "ClientLogRequest" : "Unknown";
                        dbgWrite(6, std::string("[S] Raw ") + kind + " len=" + std::to_string(raw.size()));
                    }

                    switch (parsed->type) {
                        case IncomingPacket::Type::ServerHello: {
                            runtime.Log(std::string("ServerHello (") + (leg == 0 ? "gateway" : "world") + ")");
                            std::string data;
                            if (leg == 0) {
                                data = BuildGatewayPacket(login);
                            } else if (redirect.has_value()) {
                                data = BuildRedirectPacket(login, redirect->token, redirect->user, redirect->door,
                                                           redirect->uuid, redirect->lmode, redirect->tankIdName);
                            } else {
                                runtime.Log("ServerHello on world leg without redirect data");
                            }
                            if (!data.empty() && peer) {
                                client.Send(peer, MakeTextPacket(data), true);
                                dbgWrite(1, "[C] Raw ServerHello len=" + std::to_string(data.size()));
                            }
                            break;
                        }
                        case IncomingPacket::Type::Text: {
                            EmitLuaText(runtime, 2, parsed->text);
                            std::string message = OneLine(parsed->text, 240);
                            dbgWrite(4, "[S] Text: " + OneLine(parsed->text, 200));
                            if (!message.empty() && message != lastServerText) {
                                lastServerText = message;
                                runtime.Log("Server: " + message);
                            }
                            noteLoginRejected(message);
                            break;
                        }
                        case IncomingPacket::Type::GameMessage: {
                            EmitLuaText(runtime, 3, parsed->text);
                            std::string message = OneLine(parsed->text, 240);
                            dbgWrite(4, "[S] Message: " + OneLine(parsed->text, 200));
                            if (!message.empty()) runtime.Log("Message: " + message);
                            noteLoginRejected(message);
                            break;
                        }
                        case IncomingPacket::Type::GameUpdate: {
                            const GameUpdatePacket& pkt = parsed->gameUpdate;
                            EmitLuaRaw(runtime, true, pkt);
                            {
                                int gx = 0, gy = 0, graw = 0;
                                if (GeigerDecodeSignal(pkt, gx, gy, graw)) {
                                    const std::uint64_t ts = nowMs();
                                    int area = graw;
                                    if (graw == 2) {
                                        if (gGreenValid && gGreenX == gx && gGreenY == gy &&
                                            ts >= gGreenAt && ts - gGreenAt <= 2500) {
                                            if (gGreenCount < 10) ++gGreenCount;
                                        } else {
                                            gGreenX = gx;
                                            gGreenY = gy;
                                            gGreenCount = 1;
                                        }
                                        gGreenValid = true;
                                        gGreenAt = ts;
                                        if (gGreenCount >= 2) area = 4;
                                    } else {
                                        gGreenValid = false;
                                    }
                                    gSigValid = true;
                                    gSigX = gx;
                                    gSigY = gy;
                                    gSigArea = area;
                                    gSigTs = ts;
                                }
                            }
                            if (pkt.packetType == static_cast<std::uint8_t>(GamePacketType::Npc)) {
                                const int cmd = static_cast<int>(pkt.animationType);
                                const int npcId = static_cast<int>(pkt.jumpCount);
                                const int typeParam = static_cast<int>(pkt.objectType);
                                if (npcPktLogs < 80) {
                                    ++npcPktLogs;
                                    std::string extra;
                                    for (std::size_t i = 0; i < pkt.extraData.size() && i < 64; ++i) {
                                        char hx[4];
                                        std::snprintf(hx, sizeof(hx), "%02x", pkt.extraData[i]);
                                        extra += hx;
                                    }
                                    runtime.Log("Ghost: npc pkt cmd=" + std::to_string(cmd) +
                                                " id=" + std::to_string(npcId) +
                                                " type=" + std::to_string(typeParam) +
                                                " pos=(" + std::to_string(pkt.vectorX) + "," +
                                                std::to_string(pkt.vectorY) + ") target=(" +
                                                std::to_string(pkt.vectorX2) + "," +
                                                std::to_string(pkt.vectorY2) + ") extra=" +
                                                std::to_string(pkt.extraData.size()) +
                                                " bytes=" + extra);
                                }
                                if (cmd <= 11) {
                                    const int cx = std::max(0, static_cast<int>(std::floor(
                                        std::isfinite(pkt.vectorX) ? pkt.vectorX : 0.0f)));
                                    const int cy = std::max(0, static_cast<int>(std::floor(
                                        std::isfinite(pkt.vectorY) ? pkt.vectorY : 0.0f)));
                                    const int tx = std::max(0, static_cast<int>(std::floor(
                                        std::isfinite(pkt.vectorX2) ? pkt.vectorX2 : 0.0f)));
                                    const int ty = std::max(0, static_cast<int>(std::floor(
                                        std::isfinite(pkt.vectorY2) ? pkt.vectorY2 : 0.0f)));
                                    const bool hasTarget = tx != 0 || ty != 0;
                                    std::lock_guard<std::mutex> lk(runtime.mu);
                                    auto findNpc = [&](int id) -> BotNpcInfo* {
                                        for (auto& n : runtime.npcs) {
                                            if (n.id == id) return &n;
                                        }
                                        return nullptr;
                                    };
                                    auto eraseNpc = [&](int id) {
                                        runtime.npcs.erase(std::remove_if(runtime.npcs.begin(), runtime.npcs.end(),
                                            [id](const BotNpcInfo& n) { return n.id == id; }),
                                            runtime.npcs.end());
                                    };
                                    const int nowSec = static_cast<int>(nowMs() & 0x7FFFFFFFULL);
                                    if (cmd == 1 || cmd == 7) {
                                        if (npcId != 0) eraseNpc(npcId);
                                    } else if (cmd == 2) {
                                        if (npcId != 0 || typeParam > 0) {
                                            BotNpcInfo* found = findNpc(npcId);
                                            if (!found) {
                                                BotNpcInfo fresh;
                                                fresh.id = npcId;
                                                runtime.npcs.push_back(fresh);
                                                found = &runtime.npcs.back();
                                            }
                                            found->type = typeParam;
                                            found->lastUpdate = nowSec;
                                            found->velocity = static_cast<int>(pkt.intY);
                                            found->currentX = cx;
                                            found->currentY = cy;
                                            found->targetX = hasTarget ? tx : cx;
                                            found->targetY = hasTarget ? ty : cy;
                                        }
                                    } else if (cmd == 3 || cmd == 6) {
                                        BotNpcInfo* found = npcId > 0 ? findNpc(npcId) : nullptr;
                                        if (!found && npcId > 0 && typeParam > 0) {
                                            BotNpcInfo fresh;
                                            fresh.id = npcId;
                                            fresh.type = typeParam;
                                            runtime.npcs.push_back(fresh);
                                            found = &runtime.npcs.back();
                                        }
                                        if (found) {
                                            if (typeParam > 0 && found->type == 0) found->type = typeParam;
                                            found->currentX = cx;
                                            found->currentY = cy;
                                            if (hasTarget) {
                                                found->targetX = tx;
                                                found->targetY = ty;
                                            } else {
                                                found->targetX = cx;
                                                found->targetY = cy;
                                            }
                                            found->lastUpdate = nowSec;
                                        }
                                    } else if (cmd == 4) {
                                        if (npcId != 0) eraseNpc(npcId);
                                        if (typeParam != 0 && typeParam != npcId) eraseNpc(typeParam);
                                    }
                                }
                            }
                            if (dbgMaskNow() & 4) {
                                char b[256];
                                std::snprintf(b, sizeof(b), "[S] GP type=%u netId=%u target=%u intX=%d intY=%d fX=%.1f fY=%.1f val=%u len=%zu",
                                              (unsigned)pkt.packetType, (unsigned)pkt.netId, (unsigned)pkt.targetNetId,
                                              (int)pkt.intX, (int)pkt.intY, pkt.vectorX, pkt.vectorY, (unsigned)pkt.value,
                                              pkt.extraData.size());
                                runtime.DebugLog(true, b);
                            }
                            if (pkt.packetType == static_cast<std::uint8_t>(GamePacketType::State) &&
                                selfNetId != 0 && pkt.netId == selfNetId && inWorld) {
                                float nx = pkt.vectorX, ny = pkt.vectorY;
                                if (std::isfinite(nx) && std::isfinite(ny) && nx >= 0.0f && ny >= 0.0f) {
                                    int ntx = static_cast<int>(nx / 32.0f);
                                    int nty = static_cast<int>(ny / 32.0f);
                                    if (worldW > 0 && (ntx < 0 || ntx >= worldW)) ntx = std::clamp(ntx, 0, worldW - 1);
                                    if (worldH > 0 && (nty < 0 || nty >= worldH)) nty = std::clamp(nty, 0, worldH - 1);
                                    if (ntx != localTileX || nty != localTileY) {
                                        runtime.Log("Pos corrected (" + std::to_string(localTileX) + "," +
                                                    std::to_string(localTileY) + ") -> (" + std::to_string(ntx) +
                                                    "," + std::to_string(nty) + ")");
                                    }
                                    posPx = nx;
                                    posPy = ny;
                                    localTileX = ntx;
                                    localTileY = nty;
                                    hasPos = true;
                                    rotPosFresh = true;
                                    storeRuntimePos();
                                }
                            }
                            if (pkt.packetType ==
                                static_cast<std::uint8_t>(GamePacketType::SetCharacterState)) {
                                bool antiGhost = false;
                                {
                                    std::lock_guard<std::mutex> lk(runtime.mu);
                                    antiGhost = runtime.automation.antiGhost;
                                }
                                // Anti Ghost only ignores the slowed character state on ghost contact; NPCs stay visible.
                                if (!(antiGhost && velocity < pkt.vectorY2 && gravity > pkt.vectorX2)) {
                                    hackType = pkt.value;
                                    buildLength = static_cast<std::uint8_t>(
                                        pkt.jumpCount >= 126 ? pkt.jumpCount - 126 : 0);
                                    punchLength = static_cast<std::uint8_t>(
                                        pkt.animationType >= 126 ? pkt.animationType - 126 : 0);
                                    gravity = pkt.vectorX2;
                                    velocity = pkt.vectorY2;
                                }
                            } else if (pkt.packetType ==
                                       static_cast<std::uint8_t>(GamePacketType::PingRequest)) {
                                SendPingReply(client, peer, pkt, chainStart, inWorld, hackType,
                                              buildLength, punchLength, velocity, gravity);
                            } else if (pkt.packetType ==
                                       static_cast<std::uint8_t>(GamePacketType::SendInventoryState)) {
                                const auto& d = pkt.extraData;
                                bool parsed = false;
                                int parsedCount = -1;
                                if (d.size() >= 9) {
                                    // 9-byte header variant (u32 item count). Check exact size first
                                    // so a u16 packet with trailing bytes is not misread as this one.
                                    std::uint32_t count32 = 0;
                                    std::memcpy(&count32, d.data() + 5, 4);
                                    if (count32 <= 100000 &&
                                        static_cast<std::size_t>(9) + static_cast<std::size_t>(count32) * 4 == d.size()) {
                                        std::map<int, int> next;
                                        std::unordered_set<int> nextActive;
                                        for (std::uint32_t i = 0; i < count32; ++i) {
                                            std::size_t off = 9 + (std::size_t)i * 4;
                                            std::uint16_t id = 0;
                                            std::memcpy(&id, d.data() + off, 2);
                                            int amount = d[off + 2];
                                            if (id != 0) {
                                                next[id] = amount;
                                                if (d[off + 3] & 1) nextActive.insert(id);
                                            }
                                        }
                                        parsedCount = static_cast<int>(next.size());
                                        inventoryCounts.swap(next);
                                        inventoryActive.swap(nextActive);
                                        parsed = true;
                                    }
                                }
                                if (!parsed && d.size() >= 7) {
                                    std::uint16_t itemCount = static_cast<std::uint16_t>(d[5] | (d[6] << 8));
                                    if (static_cast<std::size_t>(itemCount) <= (d.size() - 7) / 4) {
                                        std::map<int, int> next;
                                        std::unordered_set<int> nextActive;
                                        for (std::uint16_t i = 0; i < itemCount; ++i) {
                                            std::size_t off = 7 + (std::size_t)i * 4;
                                            std::uint16_t id = 0;
                                            std::memcpy(&id, d.data() + off, 2);
                                            int amount = d[off + 2];
                                            if (id != 0) {
                                                next[id] = amount;
                                                if (d[off + 3] & 1) nextActive.insert(id);
                                            }
                                        }
                                        parsedCount = static_cast<int>(next.size());
                                        inventoryCounts.swap(next);
                                        inventoryActive.swap(nextActive);
                                        parsed = true;
                                    }
                                }
                                runtime.DebugLog(true, "[INV] InvState bytes=" + std::to_string(d.size()) +
                                                       " parsed=" + (parsed ? "1" : "0") +
                                                       " items=" + std::to_string(parsedCount) +
                                                       " map=" + std::to_string(inventoryCounts.size()));
                                if (parsed) {
                                    syncInventory();
                                    invSynced = true;
                                }
                            } else if (pkt.packetType ==
                                       static_cast<std::uint8_t>(GamePacketType::ModifyItemInventory)) {
                                int itemId = static_cast<int>(pkt.value);
                                if (itemId > 0) {
                                    int cur = invCount(itemId);
                                    int delta = 0;
                                    if (pkt.jumpCount != 0) delta = -static_cast<int>(pkt.jumpCount);
                                    else if (pkt.animationType != 0) delta = static_cast<int>(pkt.animationType);
                                    int nextVal = cur;
                                    if (delta != 0) {
                                        nextVal = std::max(0, std::min(itemStackCap(itemId), cur + delta));
                                        if (nextVal == 0) {
                                            inventoryCounts.erase(itemId);
                                            inventoryActive.erase(itemId);
                                        } else {
                                            inventoryCounts[itemId] = nextVal;
                                        }
                                    }
                                    std::string dump;
                                    for (const auto& kv : inventoryCounts) {
                                        if (!dump.empty()) dump += ",";
                                        dump += std::to_string(kv.first) + ":" + std::to_string(kv.second);
                                    }
                                    runtime.DebugLog(true, "[INV] ModInv item=" + std::to_string(itemId) +
                                                           " jump=" + std::to_string((int)pkt.jumpCount) +
                                                           " anim=" + std::to_string((int)pkt.animationType) +
                                                           " target=" + std::to_string(pkt.targetNetId) +
                                                           " cur=" + std::to_string(cur) +
                                                           " delta=" + std::to_string(delta) +
                                                           " next=" + std::to_string(nextVal) +
                                                           " map=[" + dump + "]");
                                    syncInventory();
                                }
                            } else if (pkt.packetType ==
                                       static_cast<std::uint8_t>(GamePacketType::SendMapData)) {
                                int nw = 0, nh = 0, nv = 0;
                                std::vector<std::uint16_t> ntiles, nflags, nbg;
                                std::unordered_map<int, BotTileExtraInfo> nextras;
                                std::vector<BotDrop> ndrops;
                                std::string nname;
                                std::uint32_t nlastDropUid = 0;
                                if (ParseMapData(pkt.extraData, nw, nh, nv, ntiles, nflags, nbg, nextras, ndrops, nname, nlastDropUid)) {
                                    worldW = nw; worldH = nh; worldVersion = nv;
                                    tiles = std::move(ntiles);
                                    tileFlags = std::move(nflags);
                                    tileBg = std::move(nbg);
                                    tileExtras = std::move(nextras);
                                    drops = std::move(ndrops);
                                    dropIdCounter = nlastDropUid;
                                    if (!nname.empty()) {
                                        worldName = nname;
                                        if (inWorld) runtime.SetWorld(worldName, true);
                                    }
                                    rotOnMapLoaded();
                                    gMapPending = true;
                                    invSynced = false;
                                    rotPosFresh = false;
                                    pendingCollected.clear();
                                    pendingPlaces.clear();
                                    for (int i = 0; i < 25; ++i) { farmHave[i] = false; farmHits[i] = 0; farmNext[i] = 0; }
                                    {
                                        std::lock_guard<std::mutex> lk(runtime.mu);
                                        runtime.worldWidth = worldW;
                                        runtime.worldHeight = worldH;
                                        runtime.worldVersion = worldVersion;
                                        runtime.tiles = tiles;
                                        runtime.tileFlags = tileFlags;
                                        runtime.tileBg = tileBg;
                                        runtime.tileExtras = tileExtras;
                                        runtime.players.clear();
                                    }
                                    hMapPending = true;
                                    syncDrops();
                                    EmitLuaJoinWorld(runtime);
                                    runtime.Log("Map loaded: " + std::to_string(worldW) + "x" + std::to_string(worldH));
                                }
                            } else if (pkt.packetType ==
                                       static_cast<std::uint8_t>(GamePacketType::SendTileUpdateData)) {
                                if (worldW > 0 && worldH > 0 && !pkt.extraData.empty()) {
                                    int tx = pkt.intX, ty = pkt.intY;
                                    applyTileBytes(tx, ty, pkt.extraData.data(), pkt.extraData.size(), true);
                                    dbgWrite(3, "[S] TileUpdate (" + std::to_string(tx) + "," + std::to_string(ty) +
                                                    ") id=" + std::to_string(getLocalTileId(tx, ty)) +
                                                    " flag=" + std::to_string(getLocalTileFlag(tx, ty)));
                                }
                            } else if (pkt.packetType ==
                                       static_cast<std::uint8_t>(GamePacketType::SendTileUpdateDataMultiple)) {
                                const auto& data = pkt.extraData;
                                if (worldW > 0 && worldH > 0 && data.size() >= 4) {
                                    std::uint32_t count = 0;
                                    std::memcpy(&count, data.data(), 4);
                                    if (count <= 10000) {
                                        std::size_t off = 4;
                                        for (std::uint32_t i = 0; i < count; ++i) {
                                            if (off + 12 > data.size()) break;
                                            std::uint32_t tx = 0, ty = 0;
                                            std::memcpy(&tx, data.data() + off, 4);
                                            std::memcpy(&ty, data.data() + off + 4, 4);
                                            applyTileBytes(static_cast<int>(tx), static_cast<int>(ty),
                                                           data.data() + off + 8,
                                                           data.size() - (off + 8), false);
                                            dbgWrite(3, "[S] TileUpdateMulti (" + std::to_string(tx) + "," +
                                                            std::to_string(ty) + ") id=" +
                                                            std::to_string(getLocalTileId(static_cast<int>(tx), static_cast<int>(ty))));
                                            off += 12;
                                        }
                                    }
                                }
                            } else if (pkt.packetType ==
                                       static_cast<std::uint8_t>(GamePacketType::TileChangeRequest)) {
                                if (worldW > 0 && worldH > 0) {
                                    int tx = pkt.intX, ty = pkt.intY;
                                    if (tx >= 0 && ty >= 0 && tx < worldW && ty < worldH) {
                                        int itemId = static_cast<int>(pkt.value);
                                        int prevFg = getLocalTileId(tx, ty);
                                        std::uint16_t fg = static_cast<std::uint16_t>(prevFg);
                                        if (itemId == 18) fg = 0;
                                        else if (itemId > 0 && itemId < 65536) fg = static_cast<std::uint16_t>(itemId);
                                        std::uint16_t flag = static_cast<std::uint16_t>(getLocalTileFlag(tx, ty));
                                        if (fg == 0) flag = 0;
                                        else flag &= static_cast<std::uint16_t>(~0x40);
                                        setLocalTileState(tx, ty, fg, flag);
                                        int idx = ty * worldW + tx;
                                        tileExtras.erase(idx);
                                        {
                                            std::lock_guard<std::mutex> lk(runtime.mu);
                                            runtime.tileExtras.erase(idx);
                                        }
                                        if (selfNetId != 0 && pkt.netId == selfNetId &&
                                            pkt.particleRotation == 0.0f) {
                                            confirmPlace(tx, ty, fg, 0);
                                        }
                                        dbgWrite(3, "[S] TileChange (" + std::to_string(tx) + "," +
                                                        std::to_string(ty) + ") id=" + std::to_string(fg));
                                    }
                                }
                            } else if (pkt.packetType ==
                                       static_cast<std::uint8_t>(GamePacketType::SendTileTreeState)) {
                                if (worldW > 0 && worldH > 0) {
                                    int tx = pkt.intX, ty = pkt.intY;
                                    dbgWrite(3, "[S] TreeState (" + std::to_string(tx) + "," + std::to_string(ty) + ")");
                                    if (tx >= 0 && ty >= 0 && tx < worldW && ty < worldH) {
                                        setLocalTileState(tx, ty, 0, 0);
                                        int idx = ty * worldW + tx;
                                        tileExtras.erase(idx);
                                        std::lock_guard<std::mutex> lk(runtime.mu);
                                        runtime.tileExtras.erase(idx);
                                    }
                                }
                            } else if (pkt.packetType ==
                                       static_cast<std::uint8_t>(GamePacketType::ItemChangeObject)) {
                                int changeType = static_cast<int>(pkt.netId);
                                int itemId = static_cast<int>(pkt.value);
                                int amount = (pkt.floatVariable >= 1.0f && pkt.floatVariable <= 10000.0f)
                                                 ? static_cast<int>(pkt.floatVariable) : 1;
                                float fx = pkt.vectorX, fy = pkt.vectorY;
                                int tx = pkt.intX, ty = pkt.intY;
                                bool hasDropPos = false;
                                if (fx != 0.0f || fy != 0.0f) {
                                    if (fx >= 0.0f && fy >= 0.0f) {
                                        tx = static_cast<int>(fx / 32.0f);
                                        ty = static_cast<int>(fy / 32.0f);
                                        hasDropPos = true;
                                    }
                                } else if (tx >= 0 && ty >= 0) {
                                    fx = static_cast<float>(tx) * 32.0f + 16.0f;
                                    fy = static_cast<float>(ty) * 32.0f + 16.0f;
                                    hasDropPos = true;
                                }
                                if (changeType == -1) {
                                    ++dropIdCounter;
                                    if (itemId > 0 && itemId <= 65535) {
                                        BotDrop nd;
                                        nd.netId = dropIdCounter;
                                        nd.itemId = itemId;
                                        nd.x = tx; nd.y = ty;
                                        nd.px = fx; nd.py = fy;
                                        nd.hasPos = hasDropPos;
                                        nd.amount = amount;
                                        nd.seenAt = nowMs();
                                        drops.push_back(nd);
                                    }
                                } else if (changeType == -3) {
                                    std::uint32_t uid = static_cast<std::uint32_t>(pkt.targetNetId);
                                    for (auto& d : drops) {
                                        if (d.netId != uid) continue;
                                        if (itemId > 0 && itemId <= 65535) d.itemId = itemId;
                                        d.x = tx; d.y = ty; d.px = fx; d.py = fy;
                                        d.hasPos = hasDropPos; d.amount = amount;
                                        break;
                                    }
                                } else if (changeType == -2) {
                                    std::uint32_t uid = static_cast<std::uint32_t>(pkt.value);
                                    drops.erase(std::remove_if(drops.begin(), drops.end(),
                                        [uid](const BotDrop& d) { return d.netId == uid; }), drops.end());
                                    pendingCollected.erase(uid);
                                } else if (changeType > 0) {
                                    std::uint32_t uid = static_cast<std::uint32_t>(pkt.value);
                                    int collectedItem = 0, collectedAmount = 0;
                                    for (const auto& d : drops) {
                                        if (d.netId == uid) {
                                            collectedItem = d.itemId;
                                            collectedAmount = d.amount;
                                            break;
                                        }
                                    }
                                    auto pc = pendingCollected.find(uid);
                                    bool wasPending = pc != pendingCollected.end();
                                    if (collectedItem <= 0 && wasPending) {
                                        collectedItem = pc->second.itemId;
                                        collectedAmount = pc->second.amount;
                                    }
                                    pendingCollected.erase(uid);
                                    drops.erase(std::remove_if(drops.begin(), drops.end(),
                                        [uid](const BotDrop& d) { return d.netId == uid; }), drops.end());
                                    if (collectedItem > 0 && changeType == static_cast<int>(selfNetId)) {
                                        int cur = invCount(collectedItem);
                                        int add = std::max(1, collectedAmount);
                                        int next = std::min(itemStackCap(collectedItem), cur + add);
                                        inventoryCounts[collectedItem] = next;
                                        runtime.DebugLog(true, "[INV] Collect uid=" + std::to_string(uid) +
                                                               " item=" + std::to_string(collectedItem) +
                                                               " add=" + std::to_string(add) +
                                                               " " + std::to_string(cur) + "->" + std::to_string(next));
                                        syncInventory();
                                    }
                                }
                                syncDrops();
                            } else if (pkt.packetType ==
                                       static_cast<std::uint8_t>(GamePacketType::CallFunction)) {
                                auto vl = VariantList::Deserialize(pkt.extraData);
                                if (!vl) {
                                    runtime.Log("VariantList parse error");
                                    break;
                                }
                                EmitLuaVarlist(runtime, pkt.extraData);
                                dbgWrite(5, "[S] Variant " + fmtVariants(*vl));
                                std::string fn = vl->ArgString(0);
                                if (fn == "OnSendToServer") {
                                    RedirectInfo info;
                                    if (!ResolveRedirect(*vl, cachedToken, cachedUuid, info)) {
                                        runtime.Log("OnSendToServer: invalid redirect data");
                                        break;
                                    }
                                    runtime.Log("Redirect -> " + info.server + ":" + std::to_string(info.port) +
                                                " door=" + info.door);
                                    redirect = info;
                                    connectHost = info.server;
                                    connectPort = info.port;
                                    switched = true;
                                    if (bf.awaiting) bf.redirectSeen = true;
                                    if (peer) enet_peer_disconnect(peer, 0);
                                } else if (fn == "OnSuperMainStartAcceptLogonHrdxs47254722215a") {
                                    if (!enterGameSent && peer) {
                                        enterGameSent = true;
                                        client.Send(peer, MakeTextPacket("action|enter_game\n"), true);
                                        runtime.SetStatus("Entering world...");
                                        runtime.Log("enter_game sent");
                                    }
                                } else if (fn == "OnRequestWorldSelectMenu") {
                                    worldMenuSeen = true;
                                    if (inWorld) {
                                        inWorld = false;
                                        worldName.clear();
                                        joinRequested = false;
                                        runtime.SetWorld("", false);
                                        runtime.SetStatus("Not in world");
                                        runtime.Log("Left world (world select menu)");
                                    } else if (leg > 0 && peer &&
                                               !runtime.warpPending.load() && !runtime.manualWarp.load() &&
                                               !isExitWorldName(worldName)) {
                                        auto now = Clock::now();
                                        if (!joinRequested ||
                                            now - lastJoin > std::chrono::milliseconds(1500)) {
                                            SendJoinRequest(client, peer, worldName);
                                            joinRequested = true;
                                            lastJoin = now;
                                            runtime.SetStatus("Joining world " + worldName + "...");
                                            runtime.Log("Join request: " + worldName);
                                        }
                                    }
                                } else if (fn == "OnFailedToEnterWorld") {
                                    inWorld = false;
                                    runtime.SetWorld("", false);
                                    if (runtime.manualWarp.load()) {
                                        runtime.SetStatus("World join failed");
                                        runtime.Log("Failed to enter world " + worldName + " (manual warp, no retry)");
                                        joinRequested = false;
                                    } else if (isExitWorldName(worldName)) {
                                        runtime.SetStatus("Not in world");
                                        runtime.Log("Failed to enter world (no target; no retry)");
                                        joinRequested = false;
                                    } else {
                                        runtime.SetStatus("World join failed, retrying...");
                                        runtime.Log("Failed to enter world " + worldName + " - will retry");
                                        auto nowF = Clock::now();
                                        if (!runtime.warpPending.load() &&
                                            (lastJoin.time_since_epoch().count() == 0 ||
                                             nowF - lastJoin > std::chrono::milliseconds(1500))) {
                                            SendJoinRequest(client, peer, worldName);
                                            lastJoin = nowF;
                                            runtime.Log("Join request: " + worldName);
                                        }
                                        joinRequested = true;
                                    }
                                } else if (fn == "OnSpawn") {
                                    std::string spawnText = vl->ArgString(1);
                                    auto fields = ParsePipeFields(spawnText);
                                    std::string spType = fields.count("type") ? fields["type"] : "";
                                    bool isLocalSpawn = spType == "local" ||
                                                        spawnText.find("type|local") != std::string::npos;
                                    unsigned long long netIdRaw = 0;
                                    ParseU64(fields["netID"], netIdRaw);
                                    if (!netIdRaw) {
                                        long long fallback = PipeIntAt(fields, "netID", 0, 0);
                                        if (fallback > 0) netIdRaw = static_cast<unsigned long long>(fallback);
                                    }
                                    std::uint32_t spawnNetId = static_cast<std::uint32_t>(netIdRaw);
                                    if (spawnNetId == 0 && pkt.netId != 0 && pkt.netId != 0xFFFFFFFFu) {
                                        spawnNetId = pkt.netId;
                                    }
                                    float sx = PipeFloatAt(fields, "posXY", 0, 0.0f);
                                    float sy = PipeFloatAt(fields, "posXY", 1, 0.0f);
                                    bool hasSpawnPos = fields.count("posXY") != 0;
                                    int mstate = PipeIntAt(fields, "mstate", 0, 0);
                                    int smstate = PipeIntAt(fields, "smstate", 0, 0);
                                    if (!isLocalSpawn && spawnNetId != 0) {
                                        bool wantAutoLeave = false;
                                        {
                                            std::lock_guard<std::mutex> lk(runtime.mu);
                                            wantAutoLeave = runtime.automation.autoLeave;
                                        }
                                        if (wantAutoLeave && nowMs() >= autoLeaveNextMs) {
                                            autoLeaveNextMs = nowMs() + 1000;
                                            std::string who = fields.count("name") ? Trim(fields["name"])
                                                                                   : std::string("unknown");
                                            runtime.Log("Auto Leave: " + who + " spawned (netID " +
                                                        std::to_string(spawnNetId) + ") -> quit_to_exit");
                                            if (peer) {
                                                client.Send(peer, MakeGameMessagePacket("action|quit_to_exit\n"), true);
                                            } else {
                                                runtime.QueueText(3, "action|quit_to_exit\n");
                                            }
                                        }
                                    }
                                    if (!isLocalSpawn && !modDisconnect && (mstate > 0 || smstate > 0)) {
                                        bool wantAutoDisconnect = false;
                                        {
                                            std::lock_guard<std::mutex> lk(runtime.mu);
                                            wantAutoDisconnect = runtime.automation.autoDisconnect &&
                                                                 runtime.automation.autoDisconnectWhenMods;
                                        }
                                        if (wantAutoDisconnect) {
                                            std::string modName = fields.count("name") ? Trim(fields["name"])
                                                                                       : std::string("unknown");
                                            runtime.Log("Moderator detected: " + modName + " - auto disconnect");
                                            runtime.SetError("Auto disconnected: moderator detected (" + modName + ")");
                                            runtime.SetStatus("Auto disconnected (mod detected)");
                                            {
                                                std::lock_guard<std::mutex> lk(runtime.mu);
                                                runtime.autoDisconnected = true;
                                            }
                                            modDisconnect = true;
                                        }
                                    }
                                    if (isLocalSpawn) {
                                        selfNetId = spawnNetId;
                                        if (fields.find("name") != fields.end() && !Trim(fields["name"]).empty()) {
                                            std::lock_guard<std::mutex> lk(runtime.mu);
                                            if (runtime.growId.empty()) runtime.growId = Trim(fields["name"]);
                                        }
                                        if (hasSpawnPos || sx > 0.0f || sy > 0.0f) {
                                            posPx = sx;
                                            posPy = sy;
                                            localTileX = static_cast<int>(std::floor(posPx / 32.0f));
                                            localTileY = static_cast<int>(std::floor(posPy / 32.0f));
                                            hasPos = true;
                                            rotPosFresh = true;
                                        }
                                        storeRuntimePos();
                                    }
                                    if (isLocalSpawn) {
                                        inWorld = true;
                                        joinRequested = false;
                                        runtime.manualWarp.store(false);
                                        runtime.SetWorld(worldName, true);
                                        runtime.SetStatus("In game: " + worldName);
                                        runtime.Log("Spawned in " + worldName + " (netID=" +
                                                    std::to_string(selfNetId) + ")");
                                        if (peer && selfNetId != 0) {
                                            playtimeWrenchTries = 1;
                                            playtimeWrenchNextMs = nowMs() + 3000;
                                            client.Send(peer, MakeTextPacket("action|wrench\n|netid|" +
                                                                             std::to_string(selfNetId) + "\n"), true);
                                            runtime.Log("Wrench self for playtime (netID " +
                                                        std::to_string(selfNetId) + ")");
                                        }
                                    }
                                    if (spawnNetId != 0) {
                                        std::lock_guard<std::mutex> lk(runtime.mu);
                                        BotPlayerInfo* player = nullptr;
                                        for (auto& pl : runtime.players) {
                                            if (pl.netId == spawnNetId) { player = &pl; break; }
                                        }
                                        if (!player) {
                                            BotPlayerInfo fresh;
                                            fresh.netId = spawnNetId;
                                            runtime.players.push_back(std::move(fresh));
                                            player = &runtime.players.back();
                                        }
                                        if (fields.count("name") && !Trim(fields["name"]).empty())
                                            player->name = Trim(fields["name"]);
                                        if (fields.count("country")) player->country = Trim(fields["country"]);
                                        if (fields.count("gems")) player->gems = static_cast<int>(PipeIntAt(fields, "gems", 0, 0));
                                        if (fields.count("userID")) player->userId = static_cast<uint32_t>(PipeIntAt(fields, "userID", 0, 0));
                                        if (fields.count("hair")) player->hair = static_cast<int>(PipeIntAt(fields, "hair", 0, player->hair));
                                        if (fields.count("shirt")) player->shirt = static_cast<int>(PipeIntAt(fields, "shirt", 0, player->shirt));
                                        if (fields.count("pants")) player->pants = static_cast<int>(PipeIntAt(fields, "pants", 0, player->pants));
                                        if (fields.count("feet")) player->feet = static_cast<int>(PipeIntAt(fields, "feet", 0, player->feet));
                                        if (fields.count("face")) player->face = static_cast<int>(PipeIntAt(fields, "face", 0, player->face));
                                        if (fields.count("hand")) player->hand = static_cast<int>(PipeIntAt(fields, "hand", 0, player->hand));
                                        if (fields.count("back")) player->back = static_cast<int>(PipeIntAt(fields, "back", 0, player->back));
                                        if (fields.count("mask")) player->mask = static_cast<int>(PipeIntAt(fields, "mask", 0, player->mask));
                                        if (fields.count("necklace")) player->necklace = static_cast<int>(PipeIntAt(fields, "necklace", 0, player->necklace));
                                        if (fields.count("skinColor")) {
                                            player->skinColor.x = static_cast<int>(PipeIntAt(fields, "skinColor", 0, player->skinColor.x));
                                            player->skinColor.y = static_cast<int>(PipeIntAt(fields, "skinColor", 1, player->skinColor.y));
                                            player->skinColor.z = static_cast<int>(PipeIntAt(fields, "skinColor", 2, player->skinColor.z));
                                            player->skinColor.w = static_cast<int>(PipeIntAt(fields, "skinColor", 3, player->skinColor.w));
                                        }
                                        if (fields.count("clothing")) {
                                            auto cv = SplitPipeValues(fields["clothing"]);
                                            int* slots[9] = { &player->hair, &player->shirt, &player->pants, &player->feet,
                                                              &player->face, &player->hand, &player->back, &player->mask, &player->necklace };
                                            for (int ci = 0; ci < 9 && ci < (int)cv.size(); ++ci) {
                                                try { *slots[ci] = std::stoi(cv[ci]); } catch (...) {}
                                            }
                                        }
                                        if (sx > 0.0f || sy > 0.0f) {
                                            player->x = sx / 32.0f;
                                            player->y = sy / 32.0f;
                                        }
                                    }
                                } else if (fn == "OnSetPos") {
                                    const Variant* posVar = vl->Get(1);
                                    if (posVar && posVar->type == Variant::Type::Vec2) {
                                        if (selfNetId != 0 && pkt.netId == selfNetId) {
                                            if (std::isfinite(posVar->v2.x) && std::isfinite(posVar->v2.y) &&
                                                posVar->v2.x >= 0.0f && posVar->v2.y >= 0.0f) {
                                                posPx = posVar->v2.x;
                                                posPy = posVar->v2.y;
                                                localTileX = static_cast<int>(std::floor(posPx / 32.0f));
                                                localTileY = static_cast<int>(std::floor(posPy / 32.0f));
                                                hasPos = true;
                                                rotPosFresh = true;
                                                storeRuntimePos();
                                            }
                                        }
                                        if (pkt.netId != 0) {
                                            std::lock_guard<std::mutex> lk(runtime.mu);
                                            for (auto& pl : runtime.players) {
                                                if (pl.netId == pkt.netId) {
                                                    pl.x = posVar->v2.x / 32.0f;
                                                    pl.y = posVar->v2.y / 32.0f;
                                                    break;
                                                }
                                            }
                                        }
                                    }
                                } else if (fn == "OnSetBux") {
                                    std::int32_t gems = vl->ArgInt(1);
                                    runtime.SetGems(gems);
                                    runtime.Log("Gems: " + std::to_string(gems));
                                } else if (fn == "SetHasGrowID") {
                                    std::string growId = Trim(vl->ArgString(2));
                                    if (growId.empty()) {
                                        for (std::size_t i = 1; i < vl->variants.size(); ++i) {
                                            std::string a = Trim(vl->ArgString(i));
                                            if (a.empty() || a == "0" || a == "1") continue;
                                            growId = a;
                                            break;
                                        }
                                    }
                                    if (!growId.empty()) {
                                        {
                                            std::lock_guard<std::mutex> lk(runtime.mu);
                                            runtime.accountName = growId;
                                            runtime.growId = growId;
                                        }
                                        runtime.Log("Logged in as " + growId);
                                    }
                                } else if (fn == "OnDialogRequest") {
                                    std::string markup = vl->ArgString(1);
                                    auto fields = ParsePipeFields(markup);
                                    std::string low = Lower(markup);
                                    std::string playtimeText = ParsePlaytimeFromDialog(markup);
                                    int levelValue = ParseLevelFromDialog(markup);
                                    if (!playtimeText.empty() || levelValue > 0) {
                                        {
                                            std::lock_guard<std::mutex> lk(runtime.mu);
                                            if (!playtimeText.empty()) runtime.playtime = playtimeText;
                                            if (levelValue > 0) runtime.level = levelValue;
                                        }
                                        if (!playtimeText.empty()) runtime.Log("Playtime: " + playtimeText);
                                        if (levelValue > 0) runtime.Log("Level: " + std::to_string(levelValue));
                                    }
                                    BotPendingDialog kind = BotPendingDialog::None;
                                    std::uint32_t itemId = 0, count = 1;
                                    bool autoAcceptAccess = false;
                                    {
                                        std::lock_guard<std::mutex> lk(runtime.mu);
                                        kind = runtime.pendingDialog;
                                        itemId = runtime.pendingItemId;
                                        count = runtime.pendingCount;
                                        autoAcceptAccess = runtime.automation.autoAcceptAccess;
                                    }
                                    std::string reply;
                                    bool dropDialog = low.find("drop_item") != std::string::npos;
                                    bool trashDialog = low.find("trash_item") != std::string::npos;
                                    if ((kind == BotPendingDialog::Drop && dropDialog) ||
                                        (kind == BotPendingDialog::Trash && trashDialog)) {
                                        bool isTrash = kind == BotPendingDialog::Trash || trashDialog;
                                        if (!itemId) itemId = static_cast<std::uint32_t>(PipeIntAt(fields, "itemID", 0, 0));
                                        if (!count) count = 1;
                                        char body[512];
                                        std::snprintf(body, sizeof(body),
                                                      "action|dialog_return\ndialog_name|%s\nitemID|%u|\ncount|%u\n",
                                                      isTrash ? "trash_item" : "drop_item", itemId, count);
                                        reply = body;
                                        runtime.Log(std::string(isTrash ? "Trash" : "Drop") + " dialog reply item=" +
                                                    std::to_string(itemId) + " count=" + std::to_string(count));
                                        std::lock_guard<std::mutex> lk(runtime.mu);
                                        runtime.pendingDialog = BotPendingDialog::None;
                                    } else if (kind == BotPendingDialog::AccessLock ||
                                               (autoAcceptAccess && low.find("acceptlock") != std::string::npos)) {
                                        char body[256];
                                        std::snprintf(body, sizeof(body),
                                                      "action|dialog_return\ndialog_name|popup\nnetID|%u|\nbuttonClicked|acceptlock\n",
                                                      selfNetId);
                                        reply = body;
                                        std::lock_guard<std::mutex> lk(runtime.mu);
                                        runtime.pendingDialog = BotPendingDialog::AccessOk;
                                    } else if (kind == BotPendingDialog::AccessOk ||
                                               (autoAcceptAccess && low.find("acceptaccess") != std::string::npos)) {
                                        reply = "action|dialog_return\ndialog_name|acceptaccess\n";
                                        std::lock_guard<std::mutex> lk(runtime.mu);
                                        runtime.pendingDialog = BotPendingDialog::None;
                                    } else if (kind == BotPendingDialog::Vend &&
                                               low.find("vending") != std::string::npos) {
                                        reply = "action|dialog_return\ndialog_name|vending\n";
                                        std::size_t lp = 0;
                                        while (lp < markup.size()) {
                                            std::size_t le = markup.find('\n', lp);
                                            if (le == std::string::npos) le = markup.size();
                                            std::string line = markup.substr(lp, le - lp);
                                            if (line.rfind("embed_data|", 0) == 0) {
                                                auto parts = SplitPipeValues(line);
                                                if (parts.size() >= 3) reply += parts[1] + "|" + parts[2] + "|\n";
                                            }
                                            if (le == markup.size()) break;
                                            lp = le + 1;
                                        }
                                        if (low.find("addstock") != std::string::npos) {
                                            reply += "buttonClicked|addstock\n";
                                        } else if (low.find("stockitem") != std::string::npos && itemId != 0) {
                                            reply += "stockitem|" + std::to_string(itemId) + "|\n";
                                        } else {
                                            reply.clear();
                                        }
                                        std::lock_guard<std::mutex> lk(runtime.mu);
                                        runtime.pendingDialog = BotPendingDialog::None;
                                        if (!reply.empty()) {
                                            runtime.Log("Vending dialog reply item=" + std::to_string(itemId));
                                        } else {
                                            runtime.Log("Vending dialog cannot accept item=" +
                                                        std::to_string(itemId));
                                        }
                                    }
                                    if (!reply.empty()) runtime.QueueText(2, reply);
                                } else if (fn == "OnTextOverlay") {
                                    std::string raw = vl->ArgString(1);
                                    std::string low = Lower(raw);
                                    if (low.find("can't drop that here") != std::string::npos ||
                                        low.find("cant drop that here") != std::string::npos ||
                                        low.find("face somewhere with open space") != std::string::npos) {
                                        dropBlockedAt = nowMs();
                                        {
                                            std::lock_guard<std::mutex> lk(runtime.mu);
                                            if (runtime.pendingDialog == BotPendingDialog::Drop) {
                                                runtime.pendingDialog = BotPendingDialog::None;
                                            }
                                        }
                                        runtime.Log("Drop blocked: no open space, stepping");
                                    }
                                } else if (fn == "OnConsoleMessage") {
                                    std::string raw = vl->ArgString(1);
                                    std::string low = Lower(raw);
                                    dbgWrite(4, "[S] Console: " + OneLine(raw, 200));
                                    if (raw.find("You are detecting radiation") != std::string::npos) {
                                        gWorn = true;
                                        gWearPending = false;
                                    } else if (raw.find("Geiger Counter removed") != std::string::npos) {
                                        gWorn = false;
                                        gWearPending = false;
                                    } else if (raw.find("Charging Geiger Counter") != std::string::npos &&
                                               raw.find("mod added") != std::string::npos) {
                                        gWorn = false;
                                        gWearPending = false;
                                    }
                                    bool accessRequest =
                                        low.find("wants to add you to a") != std::string::npos &&
                                        low.find("wrench yourself to accept") != std::string::npos;
                                    if (accessRequest) {
                                        bool autoAccept = false;
                                        bool busy = false;
                                        std::uint32_t myNetId = 0;
                                        {
                                            std::lock_guard<std::mutex> lk(runtime.mu);
                                            autoAccept = runtime.automation.autoAcceptAccess;
                                            myNetId = runtime.selfNetId;
                                            busy = runtime.pendingDialog != BotPendingDialog::None;
                                            if (autoAccept && myNetId != 0 && !busy) {
                                                runtime.pendingDialog = BotPendingDialog::AccessLock;
                                                runtime.pendingItemId = 0;
                                                runtime.pendingCount = 1;
                                            }
                                        }
                                        if (!myNetId) myNetId = selfNetId;
                                        runtime.Log(std::string("Console access request: ") + OneLine(raw, 120));
                                        if (autoAccept && myNetId != 0 && !busy) {
                                            runtime.QueueText(2, "action|wrench\n|netid|" + std::to_string(myNetId) + "\n");
                                            runtime.Log("AutoAccept: access request -> wrench self");
                                        }
                                    }
                                } else if (!fn.empty()) {
                                    runtime.Log("CallFunction: " + fn);
                                }
                            }
                            break;
                        }
                        default:
                            break;
                    }
                    if (loginRejected || modDisconnect) {
                        if (peer) enet_peer_disconnect(peer, 0);
                        break;
                    }
                    if (switched) break;
                }
            }

            if (runtime.stopRequested.load()) break;
            {
                bool rejected = false;
                {
                    std::lock_guard<std::mutex> lk(runtime.mu);
                    rejected = runtime.loginRejected || runtime.autoDisconnected;
                }
                if (rejected) return false;
            }

            if (leg > 0 && peer) {
                std::string wanted;
                bool haveWanted = runtime.ConsumeWarp(wanted);
                bool manualWanted = runtime.manualWarp.load();
                bool rotOn = false;
                std::string rotWorld;
                {
                    std::lock_guard<std::mutex> lk(runtime.mu);
                    const auto& au = runtime.automation;
                    rotOn = au.rotationEnabled && !au.bfIdEnabled &&
                            !au.plantEnabled && !au.harvestEnabled && !au.geigerEnabled &&
                            !au.ghostEnabled;
                    rotWorld = au.rotationWorld;
                }
                std::string rotNorm;
                if (rotOn && !Trim(rotWorld).empty()) {
                    std::string raw = Trim(rotWorld);
                    std::size_t bar = raw.find(':');
                    if (bar == std::string::npos) bar = raw.find('|');
                    if (bar == std::string::npos) {
                        rotNorm = NormalizeWorldName(raw);
                    } else {
                        std::string w = NormalizeWorldName(raw.substr(0, bar));
                        std::string id = Trim(raw.substr(bar + 1));
                        if (!w.empty()) rotNorm = id.empty() ? w : (w + "|" + id);
                    }
                }
                auto mainOf = [](const std::string& w) -> std::string {
                    std::string t = Trim(w);
                    std::size_t bar = t.find(':');
                    if (bar == std::string::npos) bar = t.find('|');
                    if (bar != std::string::npos) t = t.substr(0, bar);
                    return NormalizeWorldName(t);
                };
                if (manualWanted && rotOn && !rotNorm.empty() && mainOf(worldName) == "exit") {
                    runtime.manualWarp.store(false);
                    manualWanted = false;
                }
                if (!haveWanted && !manualWanted && !rotNorm.empty()) {
                    bool inTarget = inWorld && mainOf(worldName) == mainOf(rotNorm);
                    if (!inTarget) {
                        bool stale = lastJoin.time_since_epoch().count() == 0 ||
                                     Clock::now() - lastJoin > std::chrono::milliseconds(1800);
                        if (!joinRequested || worldName != rotNorm || stale) {
                            wanted = rotNorm;
                            haveWanted = true;
                        }
                    }
                }
                if (haveWanted) {
                    std::size_t bar = wanted.find(':');
                    if (bar == std::string::npos) bar = wanted.find('|');
                    if (bar != std::string::npos) {
                        std::string world = NormalizeWorldName(wanted.substr(0, bar));
                        std::string id = Trim(wanted.substr(bar + 1));
                        wanted = id.empty() ? world : (world + "|" + id);
                    } else {
                        wanted = NormalizeWorldName(wanted);
                    }
                    if (!wanted.empty()) {
                        if (!manualWanted && inWorld && mainOf(worldName) == mainOf(wanted)) {
                            SendJoinRequest(client, peer, wanted);
                            runtime.Log("Join request (already in world): " + wanted);
                        } else {
                            worldName = wanted;
                            inWorld = false;
                            joinRequested = true;
                            lastJoin = Clock::now();
                            runtime.SetWorld("", false);
                            SendJoinRequest(client, peer, worldName);
                            runtime.SetStatus("Joining world " + worldName + "...");
                            runtime.Log("Join request: " + worldName);
                        }
                    }
                }
                if (joinRequested && !inWorld && !manualWanted) {
                    if (isExitWorldName(worldName)) {
                        joinRequested = false;
                    } else {
                        auto nowJ = Clock::now();
                        if (nowJ - lastJoin > std::chrono::milliseconds(2500)) {
                            lastJoin = nowJ;
                            SendJoinRequest(client, peer, worldName);
                            runtime.Log("Join retry: " + worldName);
                        }
                    }
                }
            }

            if (peer && inWorld) {
                std::vector<std::pair<int, std::string>> tq;
                std::vector<std::vector<uint8_t>> rq;
                {
                    std::lock_guard<std::mutex> lk(runtime.outMu);
                    tq.swap(runtime.outTextPackets);
                    rq.swap(runtime.outRawPackets);
                }
                int dbgOutMask = tq.empty() ? 0 : dbgMaskNow();
                for (const auto& tp : tq) {
                    uint8_t mt = tp.first == 3 ? 3 : 2;
                    if (tp.first == 3) client.Send(peer, MakeGameMessagePacket(tp.second), true);
                    else client.Send(peer, MakeTextPacket(tp.second), true);
                    EmitLuaText(runtime, mt, tp.second);
                    if (dbgOutMask & 2) runtime.DebugLog(true, "[C] Text: " + OneLine(tp.second, 200));
                }
                for (const auto& rp : rq) {
                    client.Send(peer, rp, true);
                    auto parsedOut = IncomingPacket::Parse(rp);
                    if (parsedOut && parsedOut->type == IncomingPacket::Type::GameUpdate) {
                        EmitLuaRaw(runtime, false, parsedOut->gameUpdate);
                    }
                }

                int mdx = 0, mdy = 0;
                auto applyMoveStep = [&](int mdx, int mdy) {
                    int ntx = localTileX + mdx;
                    int nty = localTileY + mdy;
                    if (worldW > 0 && worldH > 0) {
                        ntx = std::clamp(ntx, 0, worldW - 1);
                        nty = std::clamp(nty, 0, worldH - 1);
                    }
                    localTileX = ntx;
                    localTileY = nty;
                    posPx = static_cast<float>(ntx) * 32.0f + 6.0f;
                    posPy = static_cast<float>(nty) * 32.0f + 2.0f;
                    hasPos = true;
                    GameUpdatePacket st{};
                    st.packetType = static_cast<std::uint8_t>(GamePacketType::State);
                    st.netId = 0xFFFFFFFFu;
                    st.vectorX = posPx;
                    st.vectorY = posPy;
                    st.vectorX2 = posPx;
                    st.vectorY2 = posPy;
                    st.intX = -1;
                    st.intY = -1;
                    sendGame(st);
                    storeRuntimePos();
                    runtime.Log("Move " + std::to_string(mdx) + "," + std::to_string(mdy) +
                                " -> " + std::to_string(localTileX) + "," + std::to_string(localTileY));
                };
                if (runtime.ConsumeMove(mdx, mdy)) {
                    applyMoveStep(mdx, mdy);
                } else {
                    int ptx = 0, pty = 0;
                    if (runtime.ConsumeMovePathStep(ptx, pty)) {
                        applyMoveStep(ptx - localTileX, pty - localTileY);
                    }
                }
                if (runtime.ConsumeInteract()) {
                    float px = hasPos ? posPx : (static_cast<float>(localTileX) * 32.0f + 16.0f);
                    float py = hasPos ? posPy : (static_cast<float>(localTileY) * 32.0f + 16.0f);
                    GameUpdatePacket tp{};
                    tp.packetType = static_cast<std::uint8_t>(GamePacketType::TileChangeRequest);
                    tp.netId = 0xFFFFFFFFu;
                    tp.value = 18;
                    tp.vectorX = px;
                    tp.vectorY = py;
                    tp.intX = localTileX;
                    tp.intY = localTileY;
                    sendGame(tp);
                    runtime.Log("Interact @ " + std::to_string(localTileX) + "," + std::to_string(localTileY));
                }

                BotAutomationConfig cfgCopy;
                std::vector<int> cantTake;
                {
                    std::lock_guard<std::mutex> lk(runtime.mu);
                    cfgCopy = runtime.automation;
                    cantTake = runtime.cantTakeItems;
                }
                if (cfgCopy.antiTakeItems && !cfgCopy.antiTakeItemIds.empty()) {
                    int val = 0;
                    bool has = false;
                    for (std::size_t i = 0; i <= cfgCopy.antiTakeItemIds.size(); ++i) {
                        char c = i < cfgCopy.antiTakeItemIds.size() ? cfgCopy.antiTakeItemIds[i] : ',';
                        if (c >= '0' && c <= '9') { val = val * 10 + (c - '0'); has = true; }
                        else {
                            if (has && val > 0) cantTake.push_back(val);
                            val = 0;
                            has = false;
                        }
                    }
                }
                std::uint64_t nowTick = nowMs();
                if (!pendingPlaces.empty()) {
                    pendingPlaces.erase(std::remove_if(pendingPlaces.begin(), pendingPlaces.end(),
                        [&](const PendingPlace& p) { return p.deadline != 0 && nowTick > p.deadline; }),
                        pendingPlaces.end());
                }
                for (auto it = pendingCollected.begin(); it != pendingCollected.end(); ) {
                    if (it->second.deadline != 0 && nowTick > it->second.deadline) it = pendingCollected.erase(it);
                    else ++it;
                }

                if (playtimeWrenchTries > 0 && playtimeWrenchTries < 5 && nowTick >= playtimeWrenchNextMs) {
                    std::string pt;
                    int lv = 0;
                    {
                        std::lock_guard<std::mutex> lk(runtime.mu);
                        pt = runtime.playtime;
                        lv = runtime.level;
                    }
                    if ((pt.empty() || lv <= 0) && selfNetId != 0) {
                        client.Send(peer, MakeTextPacket("action|wrench\n|netid|" +
                                                         std::to_string(selfNetId) + "\n"), true);
                        runtime.Log("Wrench self retry for profile info");
                    }
                    ++playtimeWrenchTries;
                    playtimeWrenchNextMs = nowTick + 3000;
                }

                auto moveTick = [&](const BotAutomationConfig& cfg, const std::vector<int>& cantTake,
                                    std::uint64_t now) {
                    auto clearWalk = [&]() {
                        mvMoving = false;
                        mvRoute.clear();
                        mvSteps = 0;
                        mvGoalX = mvGoalY = -1;
                        mvNextMs = 0;
                    };
                    if (!cfg.moveEnabled) {
                        clearWalk();
                        if (!mvCfgKey.empty()) {
                            mvCfgKey.clear();
                            mvPhase = MvPhase::Init;
                            mvDropSent = false;
                            mvDropTries = 0;
                            mvGuardSteps = 0;
                            mvWarpTries = 0;
                            mvVendUnavailable = false;
                            mvRestockSent = false;
                            mvRestockSentAt = 0;
                            mvRestockLastX = -1;
                            mvRestockLastY = -1;
                            mvRestockTried.clear();
                            mvRestockRetryAt = 0;
                            mvSkipDrop.clear();
                            mvCollectNetId = 0;
                            mvCollectSince = 0;
                            dropBlockedAt = 0;
                            rotPendingWorld.clear();
                            rotPendingId.clear();
                        }
                        return;
                    }
                    const std::string inWorldCfg = Trim(cfg.moveInputWorld);
                    const std::string outWorldCfg = Trim(cfg.moveOutputWorld);
                    const bool transfer = cfg.moveItemId > 0 && !inWorldCfg.empty() && !outWorldCfg.empty();
                    if (!transfer) {
                        if (mvCfgKey != "incomplete") {
                            mvCfgKey = "incomplete";
                            mvPhase = MvPhase::Init;
                            mvDropSent = false;
                            mvDropTries = 0;
                            mvGuardSteps = 0;
                            mvWarpTries = 0;
                            mvVendUnavailable = false;
                            mvSkipDrop.clear();
                            mvCollectNetId = 0;
                            mvCollectSince = 0;
                            dropBlockedAt = 0;
                            rotPendingWorld.clear();
                            rotPendingId.clear();
                            clearWalk();
                        }
                        if (now - mvLastLog >= 3000) {
                            mvLastLog = now;
                            runtime.Log("Move: set Item ID + input/output world");
                        }
                        return;
                    }

                    const std::string key = std::to_string(cfg.moveItemId) + "|" + inWorldCfg + "|" +
                                            outWorldCfg + "|" + std::to_string(cfg.moveDropMode);
                    auto mvLog = [&](const std::string& msg) { runtime.Log("Move: " + msg); };
                    auto mvInTarget = [&](const std::string& target, bool requireMap) -> bool {
                        std::string world, id;
                        rotSplitWorld(target, world, id);
                        std::string norm = NormalizeWorldName(world);
                        if (norm.empty() || !inWorld || rotMainName(worldName) != norm) return false;
                        return !requireMap || (worldW > 0 && worldH > 0 && !tiles.empty());
                    };
                    auto mvBeginWarp = [&](const std::string& target, MvPhase after,
                                           const std::string& why) {
                        std::string world, id;
                        rotSplitWorld(target, world, id);
                        mvWarpTarget = target;
                        mvWarpNorm = NormalizeWorldName(world);
                        mvAfterSync = after;
                        mvWarpTries = 0;
                        mvDropSent = false;
                        mvDropTries = 0;
                        mvGuardSteps = 0;
                        mvNoDropSince = 0;
                        mvVendUnavailable = false;
                        mvRestockSent = false;
                        mvRestockSentAt = 0;
                        mvRestockLastX = -1;
                        mvRestockLastY = -1;
                        mvRestockTried.clear();
                        mvRestockRetryAt = 0;
                        mvCollectNetId = 0;
                        mvCollectSince = 0;
                        mvPhaseAt = now;
                        mvNextAt = 0;
                        clearWalk();
                        rotPendingWorld.clear();
                        rotPendingId.clear();
                        rotPendingSince = 0;
                        rotWarpTries = 0;
                        mvPhase = MvPhase::Warp;
                        mvLog("WARP -> " + why);
                    };
                    if (mvCfgKey != key) {
                        mvCfgKey = key;
                        mvPhase = MvPhase::Init;
                        mvDropSent = false;
                        mvDropTries = 0;
                        mvGuardSteps = 0;
                        mvWarpTries = 0;
                        mvNoDropSince = 0;
                        mvVendUnavailable = false;
                        mvRestockSent = false;
                        mvRestockSentAt = 0;
                        mvRestockLastX = -1;
                        mvRestockLastY = -1;
                        mvRestockTried.clear();
                        mvRestockRetryAt = 0;
                        mvSkipDrop.clear();
                        mvCollectNetId = 0;
                        mvCollectSince = 0;
                        dropBlockedAt = 0;
                        rotPendingWorld.clear();
                        rotPendingId.clear();
                        clearWalk();
                        mvLog("transfer enabled item=" + std::to_string(cfg.moveItemId) +
                              " input=" + inWorldCfg + " output=" + outWorldCfg);
                    }
                    const int itemId = cfg.moveItemId;
                    auto dialogBusy = [&]() -> bool {
                        std::lock_guard<std::mutex> lk(runtime.mu);
                        return runtime.pendingDialog != BotPendingDialog::None;
                    };
                    switch (mvPhase) {
                        case MvPhase::Init: {
                            mvBeginWarp(inWorldCfg, MvPhase::Collect, "initialize -> input");
                            return;
                        }
                        case MvPhase::Warp: {
                            if (now < mvNextAt) return;
                            if (mvInTarget(mvWarpTarget, false)) {
                                if (!mvInTarget(mvWarpTarget, true) || !hasPos) {
                                    if (now - mvLastLog >= 3000) {
                                        mvLastLog = now;
                                        mvLog("warp waiting for map/spawn in " + worldName);
                                    }
                                    mvNextAt = now + 200;
                                    return;
                                }
                                rotPendingWorld.clear();
                                rotPendingId.clear();
                                rotPendingSince = 0;
                                rotWarpTries = 0;
                                mvDropSent = false;
                                mvNextAt = 0;
                                mvPhase = MvPhase::Sync;
                                mvPhaseAt = now;
                                mvLog("warp arrived in " + worldName);
                                return;
                            }
                            if (!rotPendingWorld.empty()) {
                                if (now - rotPendingSince <= 8000) return;
                                mvLog("warp timeout target=" + rotPendingWorld + " now=" + worldName);
                                rotPendingWorld.clear();
                                rotPendingId.clear();
                                rotPendingSince = 0;
                                ++mvWarpTries;
                                if (mvWarpTries >= 3) {
                                    mvWarpTries = 0;
                                    mvNextAt = now + 2000;
                                    mvLog("warp retry limit reached, waiting 2s");
                                    return;
                                }
                            }
                            if (!inWorld && !mvWarpNorm.empty() &&
                                rotMainName(worldName) == mvWarpNorm) {
                                if (now - mvLastLog >= 3000) {
                                    mvLastLog = now;
                                    mvLog("warp waiting for local spawn in " + worldName);
                                }
                                mvNextAt = now + 200;
                                return;
                            }
                            if (rotRequestWarpTo(mvWarpTarget, "Move")) {
                                mvNextAt = now + 150;
                                return;
                            }
                            if (now - mvLastLog >= 3000) {
                                mvLastLog = now;
                                mvLog("warp waiting (world missing/invalid)");
                            }
                            mvNextAt = now + 500;
                            return;
                        }
                        case MvPhase::Sync: {
                            if (now < mvNextAt) return;
                            if (!mvInTarget(mvWarpTarget, false)) {
                                mvPhase = MvPhase::Warp;
                                mvPhaseAt = now;
                                mvNextAt = 0;
                                return;
                            }
                            if (worldW <= 0 || worldH <= 0 || tiles.empty() || !hasPos ||
                                selfNetId == 0) {
                                if (now - mvLastLog >= 3000) {
                                    mvLastLog = now;
                                    mvLog("SYNC waiting for map/spawn");
                                }
                                mvNextAt = now + 200;
                                return;
                            }
                            if (now - mvPhaseAt < 1200) {
                                mvNextAt = now + 100;
                                return;
                            }
                            if (!invSynced && now - mvPhaseAt < 2000) {
                                if (now - mvLastLog >= 3000) {
                                    mvLastLog = now;
                                    mvLog("SYNC waiting for inventory");
                                }
                                mvNextAt = now + 200;
                                return;
                            }
                            mvDropSent = false;
                            mvDropTries = 0;
                            mvGuardSteps = 0;
                            mvNoDropSince = 0;
                            mvNextAt = 0;
                            clearWalk();
                            mvPhase = mvAfterSync;
                            mvPhaseAt = now;
                            mvLog(std::string("SYNC done -> ") +
                                  (mvAfterSync == MvPhase::Drop ? "DROP" : "COLLECT") +
                                  " in " + worldName);
                            return;
                        }
                        case MvPhase::Collect: {
                            if (now < mvNextAt) return;
                            if (!mvInTarget(inWorldCfg, false)) {
                                mvBeginWarp(inWorldCfg, MvPhase::Collect, "not in input");
                                return;
                            }
                            if (worldW <= 0 || worldH <= 0 || tiles.empty() || !hasPos) {
                                if (now - mvLastLog >= 3000) {
                                    mvLastLog = now;
                                    mvLog("COLLECT waiting for map/spawn");
                                }
                                mvNextAt = now + 200;
                                return;
                            }
                            int cap = cfg.moveRestock ? 200 : itemStackCap(itemId);
                            int have = invCount(itemId);
                            if (have >= cap) {
                                mvBeginWarp(outWorldCfg, MvPhase::Drop,
                                            "inventory full (" + std::to_string(have) + "/" +
                                                std::to_string(cap) + ") -> output");
                                return;
                            }
                            const BotDrop* target = nullptr;
                            float best = 1e30f;
                            int bestY = 0x3fffffff;
                            int bestX = 0x3fffffff;
                            bool anyInRange = false;
                            for (const auto& d : drops) {
                                if (!d.hasPos || d.itemId != itemId) continue;
                                if (pendingCollected.count(d.netId)) continue;
                                if (d.seenAt != 0 && now < d.seenAt + 250) continue;
                                auto sk = mvSkipDrop.find(d.netId);
                                if (sk != mvSkipDrop.end() && sk->second > now) continue;
                                float ddx = std::fabs(posPx - d.px);
                                float ddy = std::fabs(posPy - d.py);
                                float dist = std::max(ddx, ddy) / 32.0f;
                                if (dist <= 5.0f) anyInRange = true;
                                int dtx = static_cast<int>(d.px / 32.0f);
                                int dty = static_cast<int>(d.py / 32.0f);
                                if (!target || dty < bestY || (dty == bestY && dtx < bestX)) {
                                    bestY = dty;
                                    bestX = dtx;
                                    best = dist;
                                    target = &d;
                                }
                            }
                            if (!target) {
                                bool pendingTarget = false;
                                for (const auto& pc : pendingCollected) {
                                    if (pc.second.itemId == itemId && pc.second.deadline > now) {
                                        pendingTarget = true;
                                        break;
                                    }
                                }
                                if (pendingTarget) {
                                    mvNoDropSince = 0;
                                    mvNextAt = now + 100;
                                    return;
                                }
                                if (mvNoDropSince == 0) mvNoDropSince = now;
                                if (now - mvNoDropSince >= 800) {
                                    if (have > 0) {
                                        mvBeginWarp(outWorldCfg, MvPhase::Drop,
                                                    "source empty, carrying " + std::to_string(have) +
                                                        " -> output");
                                        return;
                                    }
                                    mvLog("source empty, waiting for new drops");
                                    mvPhase = MvPhase::Done;
                                    mvPhaseAt = now;
                                    mvNextAt = now + 2000;
                                    clearWalk();
                                    return;
                                }
                                if (now - mvLastLog >= 3000) {
                                    mvLastLog = now;
                                    mvLog("waiting for item drops");
                                }
                                mvNextAt = now + 200;
                                return;
                            }
                            mvNoDropSince = 0;
                            if (anyInRange || best <= 5.0f) {
                                clearWalk();
                                if (best <= 5.0f && target) {
                                    if (mvCollectNetId != target->netId) {
                                        mvCollectNetId = target->netId;
                                        mvCollectSince = now;
                                    } else if (now - mvCollectSince > 6000) {
                                        mvSkipDrop[target->netId] = now + 5000;
                                        mvLog("collect timeout, skip drop at (" +
                                              std::to_string(bestX) + "," + std::to_string(bestY) + ")");
                                        mvCollectNetId = 0;
                                        mvCollectSince = 0;
                                        mvNextAt = now + 100;
                                        return;
                                    }
                                } else {
                                    mvCollectNetId = 0;
                                    mvCollectSince = 0;
                                }
                                if (rotationAutoCollect(cfg, cantTake, now, true, itemId)) {
                                    mvNextAt = now + 100;
                                    return;
                                }
                                if (now - mvLastLog >= 2000) {
                                    mvLastLog = now;
                                    mvLog("waiting to collect drops");
                                }
                                mvNextAt = now + 100;
                                return;
                            }
                            if (mvMoving && now < mvNextMs) return;
                            int tx = static_cast<int>(target->px / 32.0f);
                            int ty = static_cast<int>(target->py / 32.0f);
                            if (localTileX == tx && localTileY == ty) {
                                clearWalk();
                                mvNextAt = now + 100;
                                return;
                            }
                            if (!mvMoving || mvGoalX != tx || mvGoalY != ty) {
                                std::vector<std::pair<int, int>> route;
                                if (!rotFindRoute(tx, ty, route)) {
                                    clearWalk();
                                    mvSkipDrop[target->netId] = now + 5000;
                                    if (now - mvLastLog >= 2000) {
                                        mvLastLog = now;
                                        mvLog("no route to drop at (" + std::to_string(tx) + "," +
                                              std::to_string(ty) + ")");
                                    }
                                    mvNextAt = now + 200;
                                    return;
                                }
                                if (route.empty()) {
                                    clearWalk();
                                    mvSkipDrop[target->netId] = now + 5000;
                                    mvNextAt = now + 200;
                                    return;
                                }
                                mvRoute.assign(route.begin(), route.end());
                                mvGoalX = tx;
                                mvGoalY = ty;
                                mvMoving = true;
                                mvSteps = 0;
                            }
                            if (mvRoute.empty()) {
                                clearWalk();
                                mvNextAt = now + 100;
                                return;
                            }
                            if (++mvSteps > 600) {
                                clearWalk();
                                mvNextAt = now + 500;
                                return;
                            }
                            auto step = mvRoute.front();
                            mvRoute.pop_front();
                            rotSendStateStep(step.first, step.second, step.first < localTileX);
                            int delay = std::clamp(cfg.moveStepDelayMs, 50, 1000) +
                                        static_cast<int>(rand() % 31);
                            mvNextMs = now + static_cast<std::uint64_t>(delay);
                            mvNextAt = now + 10;
                            return;
                        }
                        case MvPhase::Drop: {
                            if (now < mvNextAt) return;
                            if (!mvInTarget(outWorldCfg, false)) {
                                mvBeginWarp(outWorldCfg, MvPhase::Drop, "not in output");
                                return;
                            }
                            if (worldW <= 0 || worldH <= 0 || tiles.empty() || !hasPos) {
                                if (now - mvLastLog >= 3000) {
                                    mvLastLog = now;
                                    mvLog("DROP waiting for map/spawn");
                                }
                                mvNextAt = now + 200;
                                return;
                            }
                            int have = invCount(itemId);
                            if (have <= 0) {
                                mvLog("drop done -> input");
                                mvBeginWarp(inWorldCfg, MvPhase::Collect, "delivery complete");
                                return;
                            }
                            if (cfg.moveRestock) {
                                if (mvRestockSent) {
                                    if (now - mvRestockSentAt < 2000) {
                                        mvNextAt = now + 100;
                                        return;
                                    }
                                    mvRestockSent = false;
                                    if (invCount(itemId) <= 0) {
                                        mvLog("restock done -> input");
                                        mvBeginWarp(inWorldCfg, MvPhase::Collect, "restock complete");
                                        return;
                                    }
                                    mvRestockTried.push_back({mvRestockLastX, mvRestockLastY});
                                    mvLog("vending full at (" + std::to_string(mvRestockLastX) +
                                          "," + std::to_string(mvRestockLastY) + ") left=" +
                                          std::to_string(invCount(itemId)));
                                    clearWalk();
                                    mvNextAt = now + 250;
                                    return;
                                }
                                if (now < mvNextMs) {
                                    mvNextAt = mvNextMs;
                                    return;
                                }
                                std::vector<std::pair<int, int>> vends;
                                for (int y = 0; y < worldH; ++y) {
                                    for (int x = 0; x < worldW; ++x) {
                                        int fg = getLocalTileId(x, y);
                                        if (fg != 2978 && fg != 9268) continue;
                                        vends.push_back({x, y});
                                    }
                                }
                                std::sort(vends.begin(), vends.end());
                                int vx = -1, vy = -1;
                                for (const auto& v : vends) {
                                    bool tried = false;
                                    for (const auto& t : mvRestockTried) {
                                        if (t.first == v.first && t.second == v.second) {
                                            tried = true;
                                            break;
                                        }
                                    }
                                    if (tried) continue;
                                    vx = v.first;
                                    vy = v.second;
                                    break;
                                }
                                if (vx < 0) {
                                    if (now >= mvRestockRetryAt) {
                                        mvRestockTried.clear();
                                        mvRestockRetryAt = now + 5000;
                                        mvLog("all vending tried/full, retry shortly");
                                    }
                                    mvNextAt = now + 1000;
                                    return;
                                }
                                if (localTileX == vx && localTileY == vy) {
                                    clearWalk();
                                    char body[220];
                                    std::snprintf(body, sizeof(body),
                                                  "action|dialog_return\ndialog_name|vending\n"
                                                  "tilex|%d|\ntiley|%d|\nbuttonClicked|addstock\n",
                                                  vx, vy);
                                    runtime.QueueText(2, body);
                                    mvRestockSent = true;
                                    mvRestockSentAt = now;
                                    mvRestockLastX = vx;
                                    mvRestockLastY = vy;
                                    mvLog("restock at (" + std::to_string(vx) + "," +
                                          std::to_string(vy) + ") item=" + std::to_string(itemId));
                                    mvNextAt = now + 200;
                                    return;
                                }
                                if (mvGoalX != vx || mvGoalY != vy || mvRoute.empty()) {
                                    std::vector<std::pair<int, int>> route;
                                    if (!rotFindRoute(vx, vy, route) || route.empty()) {
                                        mvRestockTried.push_back({vx, vy});
                                        clearWalk();
                                        mvNextAt = now + 100;
                                        return;
                                    }
                                    mvRoute.assign(route.begin(), route.end());
                                    mvGoalX = vx;
                                    mvGoalY = vy;
                                    mvSteps = 0;
                                }
                                if (mvRoute.empty() || ++mvSteps > 600) {
                                    mvRestockTried.push_back({vx, vy});
                                    clearWalk();
                                    mvNextAt = now + 100;
                                    return;
                                }
                                auto step = mvRoute.front();
                                mvRoute.pop_front();
                                rotSendStateStep(step.first, step.second, step.first < localTileX);
                                int rdelay = std::clamp(cfg.moveStepDelayMs, 50, 1000) +
                                             static_cast<int>(rand() % 31);
                                mvNextMs = now + static_cast<std::uint64_t>(rdelay);
                                mvNextAt = now + 10;
                                return;
                            }
                            if (cfg.moveDropMode == 2 && !mvVendUnavailable) {
                                struct VendCand { int x; int y; long long rank; };
                                std::vector<VendCand> vc;
                                for (int y = 0; y < worldH; ++y) {
                                    for (int x = 0; x < worldW; ++x) {
                                        if (!IsVendTileId(getLocalTileId(x, y))) continue;
                                        std::size_t idx = static_cast<std::size_t>(y) * worldW + x;
                                        auto eit = tileExtras.find(static_cast<int>(idx));
                                        int storedItem = (eit != tileExtras.end() && eit->second.type == 24)
                                                             ? eit->second.itemId : 0;
                                        if (storedItem != 0 && storedItem != itemId) continue;
                                        long long rank = (storedItem == itemId ? 0 : 1000000LL) +
                                                         std::abs(x - localTileX) + std::abs(y - localTileY);
                                        vc.push_back({x, y, rank});
                                    }
                                }
                                std::sort(vc.begin(), vc.end(), [](const VendCand& a, const VendCand& b) {
                                    return a.rank < b.rank;
                                });
                                int vendX = -1, vendY = -1;
                                std::vector<std::pair<int, int>> toVend;
                                for (const auto& c : vc) {
                                    if (c.x == localTileX && c.y == localTileY) {
                                        vendX = c.x; vendY = c.y;
                                        toVend.clear();
                                        break;
                                    }
                                    std::vector<std::pair<int, int>> route;
                                    if (rotFindRoute(c.x, c.y, route) && !route.empty()) {
                                        vendX = c.x; vendY = c.y;
                                        toVend = std::move(route);
                                        break;
                                    }
                                }
                                if (vendX < 0) {
                                    mvVendUnavailable = true;
                                    mvLog("no usable vending machine in output, dropping on ground");
                                } else if (localTileX != vendX || localTileY != vendY) {
                                    if (now < mvNextMs) return;
                                    if (mvGoalX != vendX || mvGoalY != vendY || mvRoute.empty()) {
                                        mvRoute.assign(toVend.begin(), toVend.end());
                                        mvGoalX = vendX;
                                        mvGoalY = vendY;
                                        mvSteps = 0;
                                    }
                                    if (mvRoute.empty() || ++mvSteps > 600) {
                                        clearWalk();
                                        mvVendUnavailable = true;
                                        mvLog("cannot reach vending machine, dropping on ground");
                                    } else {
                                        auto step = mvRoute.front();
                                        mvRoute.pop_front();
                                        rotSendStateStep(step.first, step.second, step.first < localTileX);
                                        int delay = std::clamp(cfg.moveStepDelayMs, 50, 1000) +
                                                    static_cast<int>(rand() % 31);
                                        mvNextMs = now + static_cast<std::uint64_t>(delay);
                                        mvNextAt = now + 10;
                                        return;
                                    }
                                } else {
                                    clearWalk();
                                    if (dialogBusy()) {
                                        mvNextAt = now + 100;
                                        return;
                                    }
                                    if (!mvDropSent) {
                                        if (mvDropTries >= 3) {
                                            mvLog("vend failed after 3 tries item=" + std::to_string(itemId));
                                            mvBeginWarp(inWorldCfg, MvPhase::Collect, "vend failed -> input");
                                            return;
                                        }
                                        {
                                            std::lock_guard<std::mutex> lk(runtime.mu);
                                            runtime.pendingDialog = BotPendingDialog::Vend;
                                            runtime.pendingItemId = static_cast<std::uint32_t>(itemId);
                                            runtime.pendingCount = 1;
                                        }
                                        GameUpdatePacket wp{};
                                        wp.packetType = static_cast<std::uint8_t>(GamePacketType::TileChangeRequest);
                                        wp.netId = 0xFFFFFFFFu;
                                        wp.value = 32;
                                        wp.vectorX = posPx;
                                        wp.vectorY = posPy;
                                        wp.intX = vendX;
                                        wp.intY = vendY;
                                        sendGame(wp);
                                        mvDropSent = true;
                                        mvDropSentAt = now;
                                        ++mvDropTries;
                                        mvNextAt = now + 300;
                                        mvLog("vend wrench at (" + std::to_string(vendX) + "," +
                                              std::to_string(vendY) + ") item=" + std::to_string(itemId));
                                        return;
                                    }
                                    if (now - mvDropSentAt > 2500) {
                                        {
                                            std::lock_guard<std::mutex> lk(runtime.mu);
                                            if (runtime.pendingDialog == BotPendingDialog::Vend) {
                                                runtime.pendingDialog = BotPendingDialog::None;
                                            }
                                        }
                                        mvDropSent = false;
                                        mvNextAt = now + 200;
                                        return;
                                    }
                                    mvNextAt = now + 100;
                                    return;
                                }
                            }
                            if (mvDropSent && dropBlockedAt > mvDropSentAt) {
                                dropBlockedAt = 0;
                                {
                                    std::lock_guard<std::mutex> lk(runtime.mu);
                                    if (runtime.pendingDialog == BotPendingDialog::Drop &&
                                        runtime.pendingItemId == static_cast<std::uint32_t>(itemId)) {
                                        runtime.pendingDialog = BotPendingDialog::None;
                                    }
                                }
                                if (mvGuardSteps < 8 && rotGuardStep(cfg.moveDropMode == 1)) {
                                    ++mvGuardSteps;
                                    mvDropSent = false;
                                    mvDropTries = 0;
                                    mvLog("drop blocked -> step #" + std::to_string(mvGuardSteps));
                                    mvNextAt = now + 250;
                                    return;
                                }
                                mvLog("drop blocked, cannot step");
                                mvDropSent = false;
                                mvDropTries = 3;
                                mvNextAt = now + 400;
                                return;
                            }
                            if (!mvDropSent) {
                                if (dialogBusy()) {
                                    if (now - mvLastLog >= 3000) {
                                        mvLastLog = now;
                                        mvLog("drop waiting dialog clear");
                                    }
                                    mvNextAt = now + 100;
                                    return;
                                }
                                if (mvDropTries >= 3) {
                                    mvLog("drop failed after 3 tries item=" +
                                          std::to_string(itemId) + " left=" + std::to_string(have));
                                    mvBeginWarp(inWorldCfg, MvPhase::Collect, "drop failed -> input");
                                    return;
                                }
                                {
                                    std::lock_guard<std::mutex> lk(runtime.mu);
                                    runtime.pendingDialog = BotPendingDialog::Drop;
                                    runtime.pendingItemId = static_cast<std::uint32_t>(itemId);
                                    runtime.pendingCount = static_cast<std::uint32_t>(have);
                                }
                                char body[160];
                                std::snprintf(body, sizeof(body), "action|drop\n|itemID|%d\n", itemId);
                                runtime.QueueText(2, body);
                                mvLog("drop item=" + std::to_string(itemId) + " count=" +
                                      std::to_string(have));
                                mvDropSent = true;
                                mvDropSentAt = now;
                                ++mvDropTries;
                                mvNextAt = now + 200;
                                return;
                            }
                            if (dialogBusy()) {
                                if (now - mvDropSentAt > 4000) {
                                    {
                                        std::lock_guard<std::mutex> lk(runtime.mu);
                                        if (runtime.pendingDialog == BotPendingDialog::Drop &&
                                            runtime.pendingItemId == static_cast<std::uint32_t>(itemId)) {
                                            runtime.pendingDialog = BotPendingDialog::None;
                                        }
                                    }
                                    mvLog("drop dialog timeout item=" + std::to_string(itemId));
                                    mvDropSent = false;
                                    mvNextAt = now + 500;
                                    return;
                                }
                                mvNextAt = now + 100;
                                return;
                            }
                            if (now - mvDropSentAt < 800) {
                                mvNextAt = now + 100;
                                return;
                            }
                            if (invCount(itemId) <= 0) {
                                mvLog("drop confirmed item=" + std::to_string(itemId));
                                mvBeginWarp(inWorldCfg, MvPhase::Collect, "delivery complete");
                                return;
                            }
                            if (now - mvDropSentAt > 1500) mvDropSent = false;
                            mvNextAt = now + 100;
                            return;
                        }
                        case MvPhase::Done: {
                            if (now < mvNextAt) return;
                            if (!mvInTarget(inWorldCfg, false)) {
                                mvBeginWarp(inWorldCfg, MvPhase::Collect, "resume in input");
                                return;
                            }
                            bool hasTarget = false;
                            for (const auto& d : drops) {
                                if (!d.hasPos || d.itemId != itemId) continue;
                                if (pendingCollected.count(d.netId)) continue;
                                auto sk = mvSkipDrop.find(d.netId);
                                if (sk != mvSkipDrop.end() && sk->second > now) continue;
                                hasTarget = true;
                                break;
                            }
                            if (hasTarget) {
                                mvNoDropSince = 0;
                                mvPhase = MvPhase::Collect;
                                mvPhaseAt = now;
                                mvNextAt = 0;
                                mvLog("new source drops detected -> COLLECT");
                                return;
                            }
                            if (invCount(itemId) > 0) {
                                mvBeginWarp(outWorldCfg, MvPhase::Drop,
                                            "carrying inventory -> output");
                                return;
                            }
                            mvNextAt = now + 2000;
                            return;
                        }
                    }
                };

                auto bfIdTick = [&](const BotAutomationConfig& cfg, std::uint64_t now) {
                    static const std::string kDefaultWordlist = OBF(
                        "https://raw.githubusercontent.com/burnism666/wordlist/refs/heads/main/wordlist.txt");
                    std::string key = cfg.bfIdWorld + "|" + cfg.bfIdWebhook + "|" + cfg.bfIdWordlist;
                    if (!bf.initialized || bf.key != key) {
                        bf = BfIdState{};
                        bf.initialized = true;
                        bf.key = key;
                        std::string src = Trim(cfg.bfIdWordlist);
                        if (src.empty()) src = kDefaultWordlist;
                        std::string content;
                        std::string low = Lower(src);
                        if (low.rfind("http://", 0) == 0 || low.rfind("https://", 0) == 0) {
                            int st = 0;
                            std::string body;
                            bool ok = DiHttpRequest(src.c_str(), "GET", nullptr, &st, &body);
                            runtime.Log("BF ID: fetch wordlist status=" + std::to_string(st) + " bytes=" +
                                        std::to_string(body.size()));
                            if (ok || st >= 200) content = body;
                        } else {
                            std::string path = src;
                            if (path.find('/') == std::string::npos && path.find('\\') == std::string::npos) {
                                path = di::DiFilesDir() + "/" + path;
                            }
                            std::FILE* f = std::fopen(path.c_str(), "rb");
                            if (f) {
                                char buf[4096];
                                std::size_t n;
                                while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) content.append(buf, n);
                                std::fclose(f);
                                runtime.Log("BF ID: loaded wordlist file bytes=" + std::to_string(content.size()));
                            } else {
                                content = src;
                            }
                        }
                        for (char& c : content) {
                            if (c == ',' || c == '\n' || c == '\r' || c == '\t' || c == ' ') c = '\n';
                        }
                        std::size_t p = 0;
                        while (p < content.size()) {
                            std::size_t e = content.find('\n', p);
                            std::string tok = content.substr(p, e == std::string::npos ? std::string::npos : e - p);
                            tok = Trim(tok);
                            if (!tok.empty() && tok.size() <= 24) bf.tokens.push_back(tok);
                            if (e == std::string::npos) break;
                            p = e + 1;
                        }
                        bf.nextAttempt = Clock::now();
                        runtime.Log("BF ID: " + std::to_string(bf.tokens.size()) + " ids loaded");
                        bfSetRuntime("Ready (" + std::to_string(bf.tokens.size()) + " ids)", 0, 0, "");
                        if (bf.tokens.empty()) {
                            bfSetRuntime("Wordlist empty", 0, 0, "");
                            return;
                        }
                    }
                    auto nowTp = Clock::now();
                    if (bf.awaiting) {
                        bool changed = bf.hasStart && hasPos &&
                                       (localTileX != bf.startX || localTileY != bf.startY);
                        if (changed || bf.redirectSeen) {
                            bf.awaiting = false;
                            bf.redirectSeen = false;
                            ++bf.found;
                            bf.lastFound = bf.currentId;
                            std::string bfWorld, tmpId;
                            rotSplitWorld(cfg.bfIdWorld, bfWorld, tmpId);
                            if (bfWorld.empty()) {
                                std::size_t bar = worldName.find('|');
                                bfWorld = bar == std::string::npos ? worldName : worldName.substr(0, bar);
                            }
                            runtime.Log("BF ID FOUND: " + bfWorld + "|" + bf.currentId + " (pos " +
                                        std::to_string(bf.startX) + "," + std::to_string(bf.startY) + " -> " +
                                        std::to_string(localTileX) + "," + std::to_string(localTileY) + ")");
                            std::string hook = Trim(cfg.bfIdWebhook);
                            if (!hook.empty()) {
                                std::string msg = "BF ID Found: " + bfWorld + " | " + bf.currentId;
                                std::string esc;
                                for (char c : msg) {
                                    if (c == '"' || c == '\\') { esc += '\\'; esc += c; }
                                    else esc += c;
                                }
                                std::string payload = "{\"content\":\"" + esc + "\"}";
                                int st = 0;
                                std::string resp;
                                DiHttpRequest(hook.c_str(), "POST", payload.c_str(), &st, &resp);
                                runtime.Log("BF ID: webhook status=" + std::to_string(st));
                            } else {
                                runtime.Log("BF ID: no webhook configured");
                            }
                            bfSetRuntime("Found " + std::to_string(bf.found) + " - trying next", bf.attempts,
                                         bf.found, bf.currentId);
                            bf.nextAttempt = nowTp;
                        } else if (nowTp >= bf.deadline) {
                            bf.awaiting = false;
                            bf.redirectSeen = false;
                        } else {
                            return;
                        }
                    }
                    if (bf.index >= bf.tokens.size()) {
                        if (!bf.done) {
                            bf.done = true;
                            runtime.Log("BF ID: done, " + std::to_string(bf.attempts) + " tried, " +
                                        std::to_string(bf.found) + " found");
                            bfSetRuntime("Done - " + std::to_string(bf.attempts) + " tried, " +
                                         std::to_string(bf.found) + " found", bf.attempts, bf.found, bf.lastFound);
                        }
                        return;
                    }
                    if (nowTp < bf.nextAttempt) return;
                    if (!hasPos) return;
                    std::string id = bf.tokens[bf.index];
                    ++bf.index;
                    ++bf.attempts;
                    std::string targetWorld, targetId;
                    rotSplitWorld(cfg.bfIdWorld, targetWorld, targetId);
                    if (targetWorld.empty()) {
                        std::size_t bar = worldName.find('|');
                        targetWorld = bar == std::string::npos ? worldName : worldName.substr(0, bar);
                    }
                    std::string req = targetWorld + "|" + id;
                    bf.awaiting = true;
                    bf.currentId = id;
                    bf.startX = localTileX;
                    bf.startY = localTileY;
                    bf.hasStart = hasPos;
                    bf.deadline = nowTp + std::chrono::milliseconds(1300);
                    bf.nextAttempt = nowTp + std::chrono::milliseconds(1500);
                    SendJoinRequest(client, peer, req);
                    runtime.Log("BF ID: try " + req + " (" + std::to_string(bf.index) + "/" +
                                std::to_string(bf.tokens.size()) + ")");
                    bfSetRuntime("Trying " + req + " (" + std::to_string(bf.index) + "/" +
                                 std::to_string(bf.tokens.size()) + ")", bf.attempts, bf.found, bf.lastFound);
                };

                if (cfgCopy.spamEnabled && hasPos) {
                    int spamDelay = std::clamp(cfgCopy.spamDelayMs, 200, 60000);
                    if (spamNextMs == 0) spamNextMs = nowTick + static_cast<std::uint64_t>(spamDelay);
                    if (nowTick >= spamNextMs) {
                        const std::string* spamTexts[4] = {&cfgCopy.spamText1, &cfgCopy.spamText2,
                                                           &cfgCopy.spamText3, &cfgCopy.spamText4};
                        int found = -1;
                        for (int k = 0; k < 4; ++k) {
                            int si = (spamIndex + k) % 4;
                            if (!Trim(*spamTexts[si]).empty()) { found = si; break; }
                        }
                        if (found >= 0) {
                            std::string clean = Trim(*spamTexts[found]);
                            for (char& c : clean) {
                                if (c == '\r' || c == '\n' || c == '\t') c = ' ';
                            }
                            clean = Trim(clean);
                            if (!clean.empty()) {
                                client.Send(peer, MakeTextPacket("action|input\n|text|" + clean + "\n"), true);
                                runtime.Log("Spam: " + clean);
                            }
                            spamIndex = (found + 1) % 4;
                        }
                        spamNextMs = nowTick + static_cast<std::uint64_t>(spamDelay);
                    }
                } else {
                    spamNextMs = 0;
                    spamIndex = 0;
                }

                const bool moveTransferActive = cfgCopy.moveEnabled && cfgCopy.moveItemId > 0 &&
                                                !cfgCopy.rotationEnabled && !cfgCopy.plantEnabled &&
                                                !cfgCopy.harvestEnabled && !cfgCopy.geigerEnabled &&
                                                !cfgCopy.ghostEnabled && !cfgCopy.bfIdEnabled &&
                                                !Trim(cfgCopy.moveInputWorld).empty() &&
                                                !Trim(cfgCopy.moveOutputWorld).empty();
                const bool rotationActive = (cfgCopy.rotationEnabled || cfgCopy.plantEnabled ||
                                             cfgCopy.harvestEnabled) && !cfgCopy.bfIdEnabled &&
                                            !cfgCopy.geigerEnabled && !cfgCopy.ghostEnabled;
                if (!rotationActive && !moveTransferActive) {
                    rotationAutoCollect(cfgCopy, cantTake, nowTick, false, 0);
                }

                bool anyBox = false;
                for (int i = 0; i < 25; ++i) {
                    if (i != 12 && cfgCopy.box[i]) { anyBox = true; break; }
                }
                auto farmGate = [&](std::uint64_t now, int base) -> bool {
                    if (now < farmPauseUntilMs) return false;
                    int interval = base + (static_cast<int>(rand() % 160) - 80);
                    if (interval < 0) interval = 0;
                    if (now - farmLastActionMs < static_cast<std::uint64_t>(interval)) return false;
                    farmLastActionMs = now;
                    ++farmActionStreak;
                    if (farmActionStreak >= 20) {
                        farmActionStreak = 0;
                        farmPauseUntilMs = now + 1500 + static_cast<std::uint64_t>(rand() % 1000);
                    }
                    return true;
                };
                if (!cfgCopy.autoFarm || cfgCopy.bfIdEnabled || cfgCopy.geigerEnabled || cfgCopy.ghostEnabled) {
                    if (pnbPrevOn) {
                        pnbPrevOn = false;
                        setModuleStatus("");
                    }
                    pnbTripState = 0;
                } else {
                    pnbPrevOn = true;
                    setModuleStatus(pnbTripState != 0 ? "Seeds -> Storage" : "Farming");
                }
                const int pnbSeedItem = cfgCopy.itemId + 1;
                if (cfgCopy.autoFarm && !Trim(cfgCopy.pnbSeedStorage).empty() && cfgCopy.itemId > 0) {
                    if (pnbTripState == 0 && invCount(pnbSeedItem) >= 200) {
                        pnbTripState = 1;
                        pnbReturnWorld = worldName;
                        pnbTripNext = 0;
                        pnbTripStarted = nowTick;
                        runtime.Log("PNB: seeds >= 200 -> seed storage " + cfgCopy.pnbSeedStorage);
                    }
                    if (pnbTripState != 0) {
                        std::string sw, sid;
                        rotSplitWorld(pnbTripState == 3 ? pnbReturnWorld : cfgCopy.pnbSeedStorage, sw, sid);
                        std::string norm = NormalizeWorldName(sw);
                        if (pnbTripState == 1) {
                            if (inWorld && !norm.empty() && rotMainName(worldName) == norm) {
                                pnbTripState = 2;
                                pnbTripNext = nowTick + 1200;
                            } else if (nowTick >= pnbTripNext) {
                                runtime.RequestWarp(cfgCopy.pnbSeedStorage);
                                pnbTripNext = nowTick + 3000;
                            }
                            if (nowTick - pnbTripStarted > 60000) pnbTripState = 0;
                        } else if (pnbTripState == 2) {
                            if (nowTick >= pnbTripNext) {
                                int cnt = invCount(pnbSeedItem);
                                if (cnt <= 0) {
                                    pnbTripState = 3;
                                    pnbTripNext = 0;
                                    runtime.Log("PNB: seed drop done -> back");
                                } else {
                                    bool busy = false;
                                    {
                                        std::lock_guard<std::mutex> lk(runtime.mu);
                                        busy = runtime.pendingDialog != BotPendingDialog::None;
                                        if (!busy) {
                                            runtime.pendingDialog = BotPendingDialog::Drop;
                                            runtime.pendingItemId = static_cast<std::uint32_t>(pnbSeedItem);
                                            runtime.pendingCount = static_cast<std::uint32_t>(cnt);
                                        }
                                    }
                                    if (!busy) {
                                        char body[160];
                                        std::snprintf(body, sizeof(body), "action|drop\n|itemID|%d\n", pnbSeedItem);
                                        runtime.QueueText(2, body);
                                    }
                                    pnbTripNext = nowTick + 900;
                                }
                            }
                        } else if (pnbTripState == 3) {
                            if (inWorld && !norm.empty() && rotMainName(worldName) == norm) {
                                pnbTripState = 0;
                            } else if (nowTick >= pnbTripNext) {
                                runtime.RequestWarp(pnbReturnWorld);
                                pnbTripNext = nowTick + 3000;
                            }
                            if (nowTick - pnbTripStarted > 120000) pnbTripState = 0;
                        }
                    }
                }
                bool pnbAtPos = true;
                if (cfgCopy.autoFarm && (cfgCopy.pnbPosX > 0 || cfgCopy.pnbPosY > 0) &&
                    worldW > 0 && worldH > 0) {
                    int px = std::clamp(cfgCopy.pnbPosX, 0, worldW - 1);
                    int py = std::clamp(cfgCopy.pnbPosY, 0, worldH - 1);
                    pnbAtPos = (localTileX == px && localTileY == py);
                    if (!pnbAtPos && nowTick >= rotTpNextMs) {
                        if (rotTpQueue.empty()) {
                            rotStartWalk(px, py, false, nowTick);
                            rotTpNextMs = nowTick + 120;
                        }
                        if (!rotTpQueue.empty()) {
                            auto p = rotTpQueue.front();
                            rotTpQueue.pop_front();
                            rotSendStateStep(p.first, p.second, p.first < localTileX);
                            rotTpNextMs = nowTick + 25;
                        }
                    }
                }
                if (!rotationActive && !moveTransferActive && cfgCopy.autoFarm && hasPos && worldW > 0 &&
                    worldH > 0 && !tiles.empty() && cfgCopy.itemId > 0 && anyBox &&
                    (cfgCopy.put || cfgCopy.breakBlocks) && pnbAtPos && pnbTripState == 0) {
                    int best = -1;
                    std::uint64_t bestNext = UINT64_MAX;
                    int bx = 0, by = 0;
                    for (int row = 0; row < 5; ++row) {
                        for (int col = 0; col < 5; ++col) {
                            int idx = row * 5 + col;
                            if (idx == 12 || !cfgCopy.box[idx]) continue;
                            int tx = localTileX + col - 2;
                            int ty = localTileY + row - 2;
                            if (tx < 0 || ty < 0 || tx >= worldW || ty >= worldH) continue;
                            if (!farmHave[idx] || farmX[idx] != tx || farmY[idx] != ty) {
                                farmHave[idx] = true;
                                farmX[idx] = tx;
                                farmY[idx] = ty;
                                farmHits[idx] = 0;
                                farmNext[idx] = 0;
                            }
                            if (farmNext[idx] > nowTick) continue;
                            if (farmNext[idx] < bestNext) {
                                best = idx;
                                bestNext = farmNext[idx];
                                bx = tx;
                                by = ty;
                            }
                        }
                    }
                    if (best >= 0) {
                        int tileId = getLocalTileId(bx, by);
                        bool wantBreak = cfgCopy.breakBlocks && tileId == cfgCopy.itemId && farmHits[best] < 4;
                        bool wantPut = cfgCopy.put && tileId == 0;
                        if (!wantBreak && !wantPut) {
                            if (tileId == cfgCopy.itemId && farmHits[best] >= 4) {
                                farmHits[best] = 0;
                                farmNext[best] = nowTick + 50;
                            } else {
                                farmNext[best] = nowTick + 100;
                            }
                        } else {
                            int delay = wantBreak ? cfgCopy.punchDelayMs : cfgCopy.placeDelayMs;
                            if (delay < 50) delay = 50;
                            if (farmGate(nowTick, delay)) {
                                if (wantBreak) {
                                    GameUpdatePacket tp{};
                                    tp.packetType = static_cast<std::uint8_t>(GamePacketType::TileChangeRequest);
                                    tp.netId = 0xFFFFFFFFu;
                                    tp.value = 18;
                                    tp.vectorX = posPx;
                                    tp.vectorY = posPy;
                                    tp.intX = bx;
                                    tp.intY = by;
                                    sendGame(tp);
                                    farmHits[best]++;
                                    farmNext[best] = nowTick + static_cast<std::uint64_t>(delay);
                                    if (farmHits[best] >= 4) {
                                        setLocalTileId(bx, by, 0);
                                        farmHits[best] = 0;
                                        farmNext[best] = nowTick + static_cast<std::uint64_t>(std::max(100, delay));
                                    }
                                } else if (wantPut) {
                                    GameUpdatePacket tp{};
                                    tp.packetType = static_cast<std::uint8_t>(GamePacketType::TileChangeRequest);
                                    tp.netId = 0xFFFFFFFFu;
                                    tp.value = static_cast<std::uint32_t>(cfgCopy.itemId);
                                    tp.vectorX = posPx;
                                    tp.vectorY = posPy;
                                    tp.intX = bx;
                                    tp.intY = by;
                                    sendGame(tp);
                                    setLocalTileId(bx, by, cfgCopy.itemId);
                                    farmHits[best] = 0;
                                    farmNext[best] = nowTick + static_cast<std::uint64_t>(delay);
                                }
                            }
                        }
                    }
                }
                if (cfgCopy.rotationEnabled || cfgCopy.plantEnabled || cfgCopy.harvestEnabled)
                    rotationTick(cfgCopy, cantTake, nowTick);
                geigerTick(cfgCopy, cantTake, nowTick);
                ghostTick(cfgCopy, cantTake, nowTick);
                if (cfgCopy.bfIdEnabled) {
                    bfActive = true;
                    bfIdTick(cfgCopy, nowTick);
                } else {
                    if (bfActive) {
                        bfActive = false;
                        bf = BfIdState{};
                        bfSetRuntime("", 0, 0, "");
                    }
                    if (cfgCopy.moveEnabled && !cfgCopy.rotationEnabled && !cfgCopy.plantEnabled &&
                        !cfgCopy.harvestEnabled && !cfgCopy.geigerEnabled && !cfgCopy.ghostEnabled)
                        moveTick(cfgCopy, cantTake, nowTick);
                }
            }

            auto now = Clock::now();
            if (peer && now - lastPingUpdate > std::chrono::milliseconds(1000)) {
                lastPingUpdate = now;
                if (peer->roundTripTime > 0) runtime.SetPing(static_cast<int>(peer->roundTripTime));
            }
        }

        if (!switched) {
            if (!runtime.stopRequested.load()) runtime.Log("Connection ended");
            return false;
        }
    }
    runtime.Log("Too many redirect hops");
    return false;
}

}  // namespace

void RunBotSession(const BotConfig& config) {
    std::shared_ptr<BotRuntime> runtime = config.runtime;
    if (!runtime) return;
    runtime->running.store(true);
    runtime->SetStatus("Starting...");
    runtime->Log("Bot session started");

    LoginInput input;
    std::string mode = Lower(config.loginMode);
    if (mode.find("grow") != std::string::npos) {
        input.mode = LoginMode::GrowId;
        input.username = config.username;
        input.password = config.password;
    } else {
        input.mode = LoginMode::Google;
        input.token = config.token;
        input.bypassLtokenCheck = config.bypassLogon;
    }

    auto normalizeTarget = [](const std::string& raw) -> std::string {
        std::string t = Trim(raw);
        if (t.empty()) return std::string();
        std::size_t bar = t.find(':');
        if (bar == std::string::npos) bar = t.find('|');
        if (bar == std::string::npos) return NormalizeWorldName(t);
        std::string world = NormalizeWorldName(t.substr(0, bar));
        std::string id = Trim(t.substr(bar + 1));
        if (world.empty()) return std::string();
        return id.empty() ? world : (world + "|" + id);
    };
    HttpClient client;
    client.SetProxy(config.proxy);
    bool rejected = false;
    bool autoDisconnected = false;
    while (!runtime->stopRequested.load()) {
        runtime->SetStatus("Logging in...");
        LoginResult login;
        bool ok = LoginAndFetchToken(
            client, input, login,
            [&runtime](const std::string& message) { runtime->Log(message); },
            &runtime->stopRequested);
        if (!ok) {
            if (runtime->stopRequested.load()) break;
            std::string error = login.error.empty() ? "unknown login error" : login.error;
            runtime->SetError(error);
            runtime->SetStatus("Login failed");
            runtime->Log("Login failed: " + error);
            if (!SleepStop(*runtime, 5000)) break;
            continue;
        }

        if (mode.find("grow") != std::string::npos) {
            if (!config.mac.empty()) login.identity.mac = config.mac;
            if (!config.rid.empty()) {
                login.identity.rid = config.rid;
                login.identity.klv = DefaultKlv(login.identity.rid, login.identity.hash);
            }
            if (!config.platform.empty()) login.identity.platformId = config.platform;
        }
        runtime->SetError("");
        runtime->SetStatus("Login OK - connecting");
        runtime->Log("Login OK -> " + login.server.server + ":" + login.server.port +
                     (login.provider ? " (provider token)" : (login.oauthFlow ? " (Google refresh)" : " (GrowID)")));
        std::string target = normalizeTarget(runtime->GetTargetWorld());
        if (NormalizeWorldName(target) == "EXIT") target.clear();
        BotAutomationConfig acfg;
        {
            std::lock_guard<std::mutex> lk(runtime->mu);
            acfg = runtime->automation;
        }
        if (acfg.rotationEnabled && !acfg.rotationWorld.empty()) {
            target = normalizeTarget(acfg.rotationWorld);
        }
        if (target.empty()) target = normalizeTarget(config.targetWorld);
        if (NormalizeWorldName(target) == "EXIT") target.clear();
        RunConnectedChain(login, *runtime, target, config.proxy);
        if (runtime->stopRequested.load()) break;
        bool autoReconnect = true;
        {
            std::lock_guard<std::mutex> lk(runtime->mu);
            rejected = runtime->loginRejected;
            autoDisconnected = runtime->autoDisconnected;
            autoReconnect = runtime->automation.autoReconnect;
        }
        if (rejected) {
            runtime->Log("Session stopped: login rejected");
            break;
        }
        if (autoDisconnected) {
            runtime->Log("Session stopped: auto disconnect");
            break;
        }
        if (!autoReconnect) {
            runtime->Log("Connection closed - auto reconnect disabled");
            break;
        }
        runtime->SetWorld("", false);
        runtime->SetPing(0);
        runtime->SetStatus("Reconnecting...");
        runtime->Log("Connection closed - reconnecting in 3s");
        if (!SleepStop(*runtime, 3000)) break;
    }

    runtime->SetWorld("", false);
    runtime->SetPing(0);
    if (!rejected && !autoDisconnected) runtime->SetStatus("Stopped");
    runtime->running.store(false);
    runtime->Log("Bot session stopped");
}

namespace {

BotRuntime* BotLuaRuntime(lua_State* L)
{
    lua_getfield(L, LUA_REGISTRYINDEX, "__di_bot_rt");
    BotRuntime* rt = static_cast<BotRuntime*>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    return rt;
}

void BotLuaSetRuntime(lua_State* L, BotRuntime* rt, bool mainState)
{
    lua_pushlightuserdata(L, rt);
    lua_setfield(L, LUA_REGISTRYINDEX, "__di_bot_rt");
    lua_pushboolean(L, mainState ? 1 : 0);
    lua_setfield(L, LUA_REGISTRYINDEX, "__di_bot_main");
}

thread_local std::atomic<bool>* t_botExtraStop = nullptr;
thread_local bool t_botInPump = false;
thread_local std::uint64_t t_botLastPumpMs = 0;

void BotLuaStopCheck(lua_State* L)
{
    if (t_botExtraStop && t_botExtraStop->load()) luaL_error(L, "bot thread stopped");
    BotRuntime* rt = BotLuaRuntime(L);
    if (rt && rt->luaStopRequested.load()) luaL_error(L, "bot lua stopped");
}

void BotLuaHook(lua_State* L, lua_Debug*)
{
    BotLuaStopCheck(L);
}

std::string BotLuaJoinArgs(lua_State* L, int first = 1)
{
    int n = lua_gettop(L);
    std::string out;
    for (int i = first; i <= n; ++i) {
        size_t len = 0;
        const char* str = luaL_tolstring(L, i, &len);
        if (str) {
            if (i > first) out += ' ';
            out.append(str, len);
        }
        lua_pop(L, 1);
    }
    return out;
}

int BotLuaLog(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    std::string msg = BotLuaJoinArgs(L);
    if (rt) rt->Log(msg);
    return 0;
}

int BotLuaToast(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    const char* s = luaL_optstring(L, 1, "");
    if (rt) rt->Log(std::string("[toast] ") + (s ? s : ""));
    lua_pushboolean(L, 1);
    return 1;
}

int BotLuaUnmappedStub(lua_State* L)
{
    luaL_checkstring(L, 1);
    lua_pushnil(L);
    return 1;
}

int BotLuaEmptyTable(lua_State* L)
{
    lua_createtable(L, 0, 0);
    return 1;
}

int BotLuaMessageBox(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    std::string title = luaL_optstring(L, 1, "DeepInternal");
    std::string content = luaL_optstring(L, 2, "");
    if (rt) rt->Log("[MessageBox] " + title + ": " + content);
    lua_pushboolean(L, 1);
    return 1;
}

void BotLuaPump(lua_State* L);

int BotLuaSleep(lua_State* L)
{
    BotLuaStopCheck(L);
    int ms = static_cast<int>(luaL_optinteger(L, 1, 0));
    if (ms < 0) ms = 0;
    if (ms > 10000) ms = 10000;
    auto end = Clock::now() + std::chrono::milliseconds(ms);
    while (true) {
        BotLuaStopCheck(L);
        BotLuaPump(L);
        auto now = Clock::now();
        if (now >= end) break;
        auto left = std::chrono::duration_cast<std::chrono::milliseconds>(end - now).count();
        if (left > 10) left = 10;
        if (left < 1) left = 1;
        std::this_thread::sleep_for(std::chrono::milliseconds(left));
    }
    return 0;
}

void BotLuaPushTankTable(lua_State* L, const std::array<uint8_t, 56>& t)
{
    auto u32 = [&](int off) {
        uint32_t v = 0;
        std::memcpy(&v, t.data() + off, 4);
        return v;
    };
    auto f32 = [&](int off) {
        float v = 0.0f;
        std::memcpy(&v, t.data() + off, 4);
        return v;
    };
    lua_createtable(L, 0, 20);
    lua_pushinteger(L, t[0]); lua_setfield(L, -2, "type");
    lua_pushinteger(L, t[1]); lua_setfield(L, -2, "objtype");
    lua_pushinteger(L, t[2]); lua_setfield(L, -2, "count1");
    lua_pushinteger(L, t[3]); lua_setfield(L, -2, "count2");
    lua_pushnumber(L, (lua_Number)u32(4)); lua_setfield(L, -2, "netid");
    lua_pushinteger(L, (lua_Integer)(int32_t)u32(8)); lua_setfield(L, -2, "item");
    lua_pushnumber(L, (lua_Number)u32(12)); lua_setfield(L, -2, "flags");
    lua_pushnumber(L, f32(16)); lua_setfield(L, -2, "float1");
    lua_pushinteger(L, (lua_Integer)(int32_t)u32(20)); lua_setfield(L, -2, "int_data");
    lua_pushnumber(L, f32(24)); lua_setfield(L, -2, "pos_x");
    lua_pushnumber(L, f32(28)); lua_setfield(L, -2, "pos_y");
    lua_pushnumber(L, f32(32)); lua_setfield(L, -2, "pos2_x");
    lua_pushnumber(L, f32(36)); lua_setfield(L, -2, "pos2_y");
    lua_pushnumber(L, f32(40)); lua_setfield(L, -2, "float2");
    lua_pushinteger(L, (lua_Integer)(int32_t)u32(44)); lua_setfield(L, -2, "int_x");
    lua_pushinteger(L, (lua_Integer)(int32_t)u32(48)); lua_setfield(L, -2, "int_y");
    lua_pushnumber(L, (lua_Number)u32(52)); lua_setfield(L, -2, "data_size");
    lua_pushinteger(L, t[1]); lua_setfield(L, -2, "padding1");
    lua_pushinteger(L, t[2]); lua_setfield(L, -2, "padding2");
    lua_pushinteger(L, t[3]); lua_setfield(L, -2, "padding3");
    lua_pushinteger(L, (lua_Integer)(int32_t)u32(8)); lua_setfield(L, -2, "secid");
    lua_pushnumber(L, (lua_Number)u32(12)); lua_setfield(L, -2, "state");
    lua_pushnumber(L, f32(16)); lua_setfield(L, -2, "padding4");
    lua_pushinteger(L, (lua_Integer)(int32_t)u32(20)); lua_setfield(L, -2, "value");
    lua_pushnumber(L, f32(24)); lua_setfield(L, -2, "x");
    lua_pushnumber(L, f32(28)); lua_setfield(L, -2, "y");
    lua_pushnumber(L, f32(32)); lua_setfield(L, -2, "speedx");
    lua_pushnumber(L, f32(36)); lua_setfield(L, -2, "speedy");
    lua_pushinteger(L, (lua_Integer)(int32_t)u32(40)); lua_setfield(L, -2, "padding5");
    lua_pushinteger(L, (lua_Integer)(int32_t)u32(44)); lua_setfield(L, -2, "punchx");
    lua_pushinteger(L, (lua_Integer)(int32_t)u32(48)); lua_setfield(L, -2, "punchy");
}

void BotLuaPushCallbacks(lua_State* L)
{
    lua_getfield(L, LUA_REGISTRYINDEX, "DeepInternalCallbacks");
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setfield(L, LUA_REGISTRYINDEX, "DeepInternalCallbacks");
    }
}

void BotLuaStoreCallback(lua_State* L, const char* name, const char* ev, int fnIndex)
{
    BotLuaPushCallbacks(L);
    lua_getfield(L, -1, ev);
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setfield(L, -3, ev);
    }
    lua_pushvalue(L, fnIndex);
    lua_setfield(L, -2, name);
    lua_pop(L, 2);
}

int BotLuaAddCallback(lua_State* L)
{
    const char* name = luaL_checkstring(L, 1);
    const char* ev = luaL_checkstring(L, 2);
    luaL_checktype(L, 3, LUA_TFUNCTION);
    BotLuaStoreCallback(L, name, ev, 3);
    lua_pushboolean(L, 1);
    return 1;
}

const char* BotLuaCanonicalHookEvent(const char* ev)
{
    if (!ev) return "OnUpdate";
    if (!_stricmp(ev, "OnTextPacket") || !_stricmp(ev, "ontextpacket")) return "OnPacket";
    if (!_stricmp(ev, "OnVarlist") || !_stricmp(ev, "onvarlist")) return "OnVarlist";
    if (!_stricmp(ev, "OnRender") || !_stricmp(ev, "onrender")) return "OnRender";
    if (!_stricmp(ev, "OnJoinWorld") || !_stricmp(ev, "onjoinworld")) return "OnJoinWorld";
    if (!_stricmp(ev, "OnUpdate") || !_stricmp(ev, "onupdate")) return "OnUpdate";
    if (!_stricmp(ev, "OnRawPacket") || !_stricmp(ev, "onrawpacket")) return "OnRawPacket";
    if (!_stricmp(ev, "OnIncomingRawPacket") || !_stricmp(ev, "onincomingrawpacket")) return "OnIncomingRawPacket";
    return ev;
}

int BotLuaAddHook(lua_State* L)
{
    const char* ev = luaL_checkstring(L, 1);
    const char* name = luaL_optstring(L, 2, ev);
    luaL_checktype(L, 3, LUA_TFUNCTION);
    BotLuaStoreCallback(L, (name && *name) ? name : ev, BotLuaCanonicalHookEvent(ev), 3);
    lua_pushboolean(L, 1);
    return 1;
}

int BotLuaRemoveCallback(lua_State* L)
{
    const char* name = luaL_checkstring(L, 1);
    BotLuaPushCallbacks(L);
    lua_pushnil(L);
    while (lua_next(L, -2) != 0) {
        if (lua_istable(L, -1)) {
            lua_pushnil(L);
            lua_setfield(L, -2, name);
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return 0;
}

int BotLuaRemoveCallbacks(lua_State* L)
{
    lua_pushnil(L);
    lua_setfield(L, LUA_REGISTRYINDEX, "DeepInternalCallbacks");
    return 0;
}

bool BotLuaGatherCallbacks(lua_State* L, const char* ev, std::vector<int>& refs)
{
    lua_getfield(L, LUA_REGISTRYINDEX, "DeepInternalCallbacks");
    if (!lua_istable(L, -1)) { lua_pop(L, 1); return false; }
    lua_getfield(L, -1, ev);
    if (!lua_istable(L, -1)) { lua_pop(L, 2); return false; }
    lua_pushnil(L);
    while (lua_next(L, -2) != 0) {
        if (lua_isfunction(L, -1)) {
            lua_pushvalue(L, -1);
            refs.push_back(luaL_ref(L, LUA_REGISTRYINDEX));
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 2);
    return !refs.empty();
}

template <typename PushArgs>
bool BotLuaInvokeEvent(lua_State* L, const char* ev, int nargs, PushArgs&& pushArgs)
{
    std::vector<int> refs;
    if (!BotLuaGatherCallbacks(L, ev, refs)) return false;
    bool blocked = false;
    BotRuntime* rt = BotLuaRuntime(L);
    for (int ref : refs) {
        lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
        pushArgs(L);
        if (lua_pcall(L, nargs, 1, 0) != LUA_OK) {
            const char* err = lua_tostring(L, -1);
            if (rt && !rt->luaStopRequested.load()) {
                rt->Log(std::string("Lua callback error: ") + (err ? err : "unknown"));
            }
            lua_pop(L, 1);
        } else {
            if (lua_toboolean(L, -1)) blocked = true;
            lua_pop(L, 1);
        }
        luaL_unref(L, LUA_REGISTRYINDEX, ref);
    }
    return blocked;
}

bool BotLuaHasCallbacks(lua_State* L)
{
    bool has = false;
    lua_getfield(L, LUA_REGISTRYINDEX, "DeepInternalCallbacks");
    if (lua_istable(L, -1)) {
        lua_pushnil(L);
        while (!has && lua_next(L, -2) != 0) {
            int valIdx = lua_gettop(L);
            if (lua_istable(L, valIdx)) {
                lua_pushnil(L);
                while (lua_next(L, valIdx) != 0) {
                    if (lua_isfunction(L, -1)) has = true;
                    lua_pop(L, 1);
                    if (has) { lua_pop(L, 1); break; }
                }
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    if (has) return true;
    lua_getfield(L, LUA_REGISTRYINDEX, "DeepInternalOnPacket");
    has = lua_isfunction(L, -1) != 0;
    lua_pop(L, 1);
    return has;
}

void BotLuaPushVariantValue(lua_State* L, const Variant& v)
{
    switch (v.type) {
        case Variant::Type::Float: lua_pushnumber(L, v.f); break;
        case Variant::Type::String: lua_pushlstring(L, v.s.data(), v.s.size()); break;
        case Variant::Type::Vec2:
            lua_createtable(L, 0, 2);
            lua_pushnumber(L, v.v2.x); lua_setfield(L, -2, "x");
            lua_pushnumber(L, v.v2.y); lua_setfield(L, -2, "y");
            break;
        case Variant::Type::Vec3:
            lua_createtable(L, 0, 3);
            lua_pushnumber(L, v.v2.x); lua_setfield(L, -2, "x");
            lua_pushnumber(L, v.v2.y); lua_setfield(L, -2, "y");
            lua_pushnumber(L, v.vz); lua_setfield(L, -2, "z");
            break;
        case Variant::Type::Unsigned: lua_pushinteger(L, (lua_Integer)v.u); break;
        case Variant::Type::Signed: lua_pushinteger(L, (lua_Integer)v.i); break;
        default: lua_pushnil(L); break;
    }
}

void BotLuaInvokeOnPacketRegistry(lua_State* L, const std::array<uint8_t, 56>& t, int dir)
{
    lua_getfield(L, LUA_REGISTRYINDEX, "DeepInternalOnPacket");
    if (!lua_isfunction(L, -1)) { lua_pop(L, 1); return; }
    lua_pushvalue(L, -1);
    lua_createtable(L, 0, 7);
    uint32_t netId = 0, flags = 0;
    float fv = 0.0f;
    int32_t ix = 0, iy = 0;
    std::memcpy(&netId, t.data() + 4, 4);
    std::memcpy(&flags, t.data() + 12, 4);
    std::memcpy(&fv, t.data() + 16, 4);
    std::memcpy(&ix, t.data() + 44, 4);
    std::memcpy(&iy, t.data() + 48, 4);
    lua_pushinteger(L, t[0]); lua_setfield(L, -2, "type");
    lua_pushinteger(L, dir); lua_setfield(L, -2, "dir");
    lua_pushinteger(L, (lua_Integer)netId); lua_setfield(L, -2, "netid");
    lua_pushinteger(L, (lua_Integer)flags); lua_setfield(L, -2, "flags");
    lua_pushnumber(L, fv); lua_setfield(L, -2, "float");
    lua_pushinteger(L, ix); lua_setfield(L, -2, "x");
    lua_pushinteger(L, iy); lua_setfield(L, -2, "y");
    if (lua_pcall(L, 1, 0, 0) != LUA_OK) {
        const char* err = lua_tostring(L, -1);
        BotRuntime* rt = BotLuaRuntime(L);
        if (rt && !rt->luaStopRequested.load()) {
            rt->Log(std::string("onPacket error: ") + (err ? err : "unknown"));
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
}

void BotLuaPump(lua_State* L)
{
    if (!L || t_botInPump) return;
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) return;
    t_botInPump = true;
    bool isMain = true;
    lua_getfield(L, LUA_REGISTRYINDEX, "__di_bot_main");
    if (!lua_isnil(L, -1)) isMain = lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);

    std::uint64_t now = GetTickCount64();
    double dt = t_botLastPumpMs ? (double)(now - t_botLastPumpMs) / 1000.0 : 0.0;
    t_botLastPumpMs = now;
    if (dt < 0.0) dt = 0.0;
    if (dt > 1.0) dt = 1.0;

    if (isMain) {
        std::deque<BotLuaEvent> batch;
        if (rt->PopLuaEvents(batch)) {
            for (const BotLuaEvent& ev : batch) {
                if (ev.type == BotLuaEventType::Text) {
                    BotLuaInvokeEvent(L, "OnPacket", 2, [&](lua_State* S) {
                        lua_pushinteger(S, ev.msgType);
                        lua_pushlstring(S, ev.text.data(), ev.text.size());
                    });
                } else if (ev.type == BotLuaEventType::RawIncoming || ev.type == BotLuaEventType::RawOutgoing) {
                    bool incoming = ev.type == BotLuaEventType::RawIncoming;
                    BotLuaInvokeEvent(L, incoming ? "OnIncomingRawPacket" : "OnRawPacket", 1, [&](lua_State* S) {
                        BotLuaPushTankTable(S, ev.tank);
                    });
                    BotLuaInvokeOnPacketRegistry(L, ev.tank, incoming ? 0 : 1);
                } else if (ev.type == BotLuaEventType::Varlist) {
                    auto vl = VariantList::Deserialize(ev.data);
                    BotLuaInvokeEvent(L, "OnVarlist", 2, [&](lua_State* S) {
                        lua_createtable(S, vl ? (int)vl->variants.size() : 0, 0);
                        if (vl) {
                            for (std::size_t i = 0; i < vl->variants.size(); ++i) {
                                BotLuaPushVariantValue(S, vl->variants[i]);
                                lua_rawseti(S, -2, (lua_Integer)i);
                            }
                        }
                        lua_pushlstring(S, ev.data.empty() ? "" : (const char*)ev.data.data(), ev.data.size());
                    });
                } else if (ev.type == BotLuaEventType::JoinWorld) {
                    BotLuaInvokeEvent(L, "OnJoinWorld", 0, [](lua_State*) {});
                }
            }
        }
    }

    BotLuaInvokeEvent(L, "OnUpdate", 1, [&](lua_State* S) { lua_pushnumber(S, dt); });
    BotLuaInvokeEvent(L, "OnRender", 0, [](lua_State*) {});
    t_botInPump = false;
}

void BotLuaPushTimerTable(lua_State* L, bool create)
{
    lua_getfield(L, LUA_REGISTRYINDEX, "DeepInternalTimers");
    if (lua_istable(L, -1)) return;
    lua_pop(L, 1);
    if (!create) { lua_pushnil(L); return; }
    lua_newtable(L);
    lua_pushvalue(L, -1);
    lua_setfield(L, LUA_REGISTRYINDEX, "DeepInternalTimers");
}

int BotLuaTimerCreate(lua_State* L)
{
    const char* name = luaL_checkstring(L, 1);
    lua_Number delay = luaL_optnumber(L, 2, 0.0);
    lua_Integer reps = luaL_optinteger(L, 3, 0);
    luaL_checktype(L, 4, LUA_TFUNCTION);
    if (delay < 0.0) delay = 0.0;
    if (reps < 0) reps = 0;
    int nargs = lua_gettop(L);
    BotLuaPushTimerTable(L, true);
    lua_createtable(L, 0, 5);
    lua_pushnumber(L, delay); lua_setfield(L, -2, "delay");
    lua_pushnumber(L, delay); lua_setfield(L, -2, "next");
    lua_pushinteger(L, reps); lua_setfield(L, -2, "reps");
    lua_pushvalue(L, 4); lua_setfield(L, -2, "func");
    lua_createtable(L, nargs > 4 ? nargs - 4 : 0, 0);
    for (int i = 5; i <= nargs; ++i) {
        lua_pushvalue(L, i);
        lua_rawseti(L, -2, i - 4);
    }
    lua_setfield(L, -2, "args");
    lua_pushvalue(L, 1);
    lua_insert(L, -2);
    lua_settable(L, -3);
    lua_pop(L, 1);
    return 0;
}

int BotLuaTimerDestroy(lua_State* L)
{
    const char* name = luaL_checkstring(L, 1);
    BotLuaPushTimerTable(L, false);
    if (!lua_istable(L, -1)) { lua_pop(L, 1); lua_pushboolean(L, 0); return 1; }
    lua_pushvalue(L, 1);
    lua_pushnil(L);
    lua_settable(L, -3);
    lua_pop(L, 1);
    (void)name;
    lua_pushboolean(L, 1);
    return 1;
}

int BotLuaTimerExists(lua_State* L)
{
    const char* name = luaL_checkstring(L, 1);
    BotLuaPushTimerTable(L, false);
    if (!lua_istable(L, -1)) { lua_pop(L, 1); lua_pushboolean(L, 0); return 1; }
    lua_getfield(L, -1, name);
    bool ok = !lua_isnil(L, -1);
    lua_pop(L, 2);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int BotLuaTimerUpdate(lua_State* L)
{
    lua_Number dt = luaL_optnumber(L, 1, 0.0);
    if (dt < 0.0) dt = 0.0;
    BotLuaPushTimerTable(L, false);
    if (!lua_istable(L, -1)) { lua_pop(L, 1); return 0; }
    struct DueTimer { int FuncRef; int ArgsRef; };
    std::vector<DueTimer> due;
    lua_pushnil(L);
    while (lua_next(L, -2) != 0) {
        if (lua_istable(L, -1)) {
            lua_getfield(L, -1, "next");
            lua_Number next = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
            lua_pop(L, 1);
            next -= dt;
            if (next <= 0.0) {
                lua_getfield(L, -1, "delay");
                lua_Number delay = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
                lua_pop(L, 1);
                if (delay < 0.0) delay = 0.0;
                lua_getfield(L, -1, "reps");
                lua_Integer reps = lua_isnumber(L, -1) ? (lua_Integer)lua_tointeger(L, -1) : 0;
                lua_pop(L, 1);
                if (reps == 1) {
                    lua_pushvalue(L, -2);
                    lua_pushnil(L);
                    lua_settable(L, -5);
                } else {
                    if (reps > 1) {
                        lua_pushinteger(L, reps - 1);
                        lua_setfield(L, -2, "reps");
                    }
                    lua_pushnumber(L, delay);
                    lua_setfield(L, -2, "next");
                }
                lua_getfield(L, -1, "func");
                if (lua_isfunction(L, -1)) {
                    int funcRef = luaL_ref(L, LUA_REGISTRYINDEX);
                    lua_getfield(L, -1, "args");
                    if (!lua_istable(L, -1)) { lua_pop(L, 1); lua_newtable(L); }
                    int argsRef = luaL_ref(L, LUA_REGISTRYINDEX);
                    due.push_back({ funcRef, argsRef });
                } else {
                    lua_pop(L, 1);
                }
            } else {
                lua_pushnumber(L, next);
                lua_setfield(L, -2, "next");
            }
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    for (auto& d : due) {
        BotLuaStopCheck(L);
        lua_rawgeti(L, LUA_REGISTRYINDEX, d.FuncRef);
        lua_rawgeti(L, LUA_REGISTRYINDEX, d.ArgsRef);
        int argsIdx = lua_gettop(L);
        int nargs = (int)luaL_len(L, argsIdx);
        for (int i = 1; i <= nargs; ++i) lua_rawgeti(L, argsIdx, i);
        lua_remove(L, argsIdx);
        if (lua_pcall(L, nargs, 0, 0) != LUA_OK) {
            const char* err = lua_tostring(L, -1);
            BotRuntime* rt = BotLuaRuntime(L);
            if (rt && !rt->luaStopRequested.load()) {
                rt->Log(std::string("timer error: ") + (err ? err : "unknown"));
            }
            lua_pop(L, 1);
        }
        luaL_unref(L, LUA_REGISTRYINDEX, d.FuncRef);
        luaL_unref(L, LUA_REGISTRYINDEX, d.ArgsRef);
    }
    return 0;
}

struct BotLuaWorldSnapshot {
    int w = 0;
    int h = 0;
    int localX = 0;
    int localY = 0;
    bool hasPos = false;
    float posX = 0.0f;
    float posY = 0.0f;
    int zoom = 100;
    std::uint32_t selfNetId = 0;
    bool inWorld = false;
    std::string worldName;
    std::vector<std::uint16_t> tiles;
    std::vector<std::uint16_t> flags;
    std::vector<std::uint16_t> bg;
    std::unordered_map<int, BotTileExtraInfo> extras;
};

void BotLuaCopyWorld(BotRuntime* rt, BotLuaWorldSnapshot& out)
{
    if (!rt) return;
    std::lock_guard<std::mutex> lk(rt->mu);
    out.w = rt->worldWidth;
    out.h = rt->worldHeight;
    out.localX = rt->localTileX;
    out.localY = rt->localTileY;
    out.hasPos = rt->hasPos;
    out.posX = rt->posX;
    out.posY = rt->posY;
    out.zoom = rt->cameraZoom;
    out.selfNetId = rt->selfNetId;
    out.inWorld = rt->inWorld;
    out.worldName = rt->world;
    out.tiles = rt->tiles;
    out.flags = rt->tileFlags;
    out.bg = rt->tileBg;
    out.extras = rt->tileExtras;
}

bool BotLuaSnapshotTile(const BotLuaWorldSnapshot& snap, int x, int y, int& fg, int& flag, int* bg = nullptr)
{
    fg = 0;
    flag = 0;
    if (bg) *bg = 0;
    if (x < 0 || y < 0 || x >= snap.w || y >= snap.h) return false;
    std::size_t idx = (std::size_t)y * (std::size_t)snap.w + (std::size_t)x;
    if (idx < snap.tiles.size()) fg = snap.tiles[idx];
    if (idx < snap.flags.size()) flag = snap.flags[idx];
    if (bg && idx < snap.bg.size()) *bg = snap.bg[idx];
    return true;
}

bool BotLuaIsSolidItem(int id)
{
    if (id <= 0) return false;
    ItemInfoFull info{};
    if (!ItemDbInfo((uint32_t)id, &info)) return true;
    switch (info.CollisionType) {
        case 0:
        case 2:
        case 5:
        case 12:
            return false;
        default:
            return true;
    }
}

bool BotLuaTouchSolidItem(int id)
{
    if (id <= 0) return false;
    uint8_t t = 0;
    if (!ItemDbType((uint32_t)id, &t)) return true;
    return !(t == 2 || t == 13 || t == 26);
}

void BotLuaPushTileFlags(lua_State* L, int flags)
{
    unsigned f = (unsigned)flags;
    lua_createtable(L, 0, 18);
    lua_pushboolean(L, (f & 0x0002) != 0); lua_setfield(L, -2, "locked");
    lua_pushboolean(L, (f & 0x0100) != 0); lua_setfield(L, -2, "area");
    lua_pushboolean(L, (f & 0x0020) != 0); lua_setfield(L, -2, "flipped");
    lua_pushboolean(L, (f & 0x0040) != 0); lua_setfield(L, -2, "enabled");
    lua_pushboolean(L, (f & 0x0080) != 0); lua_setfield(L, -2, "public");
    lua_pushboolean(L, (f & 0x0200) != 0); lua_setfield(L, -2, "silenced");
    lua_pushboolean(L, (f & 0x0400) != 0); lua_setfield(L, -2, "water");
    lua_pushboolean(L, (f & 0x0800) != 0); lua_setfield(L, -2, "glue");
    lua_pushboolean(L, (f & 0x1000) != 0); lua_setfield(L, -2, "burn");
    lua_pushboolean(L, (f & 0xE000) != 0); lua_setfield(L, -2, "painted");
    lua_pushboolean(L, (f & 0x0001) != 0); lua_setfield(L, -2, "tileExtra");
    lua_pushboolean(L, (f & 0x0004) != 0); lua_setfield(L, -2, "wasSpliced");
    lua_pushboolean(L, (f & 0x0008) != 0); lua_setfield(L, -2, "willSpawnSeedToo");
    lua_pushboolean(L, (f & 0x0010) != 0); lua_setfield(L, -2, "seed");
    lua_pushboolean(L, (f & 0x2000) != 0); lua_setfield(L, -2, "red");
    lua_pushboolean(L, (f & 0x4000) != 0); lua_setfield(L, -2, "green");
    lua_pushboolean(L, (f & 0x8000) != 0); lua_setfield(L, -2, "blue");
}

void BotLuaPushTileTable(lua_State* L, int x, int y, int fg, int bg, int flags)
{
    lua_createtable(L, 0, 24);
    lua_pushinteger(L, fg); lua_setfield(L, -2, "fg");
    lua_pushinteger(L, bg); lua_setfield(L, -2, "bg");
    lua_pushinteger(L, x); lua_setfield(L, -2, "pos_x");
    lua_pushinteger(L, y); lua_setfield(L, -2, "pos_y");
    lua_pushinteger(L, x); lua_setfield(L, -2, "x");
    lua_pushinteger(L, y); lua_setfield(L, -2, "y");
    lua_createtable(L, 0, 2);
    lua_pushinteger(L, x); lua_setfield(L, -2, "x");
    lua_pushinteger(L, y); lua_setfield(L, -2, "y");
    lua_setfield(L, -2, "pos");
    lua_pushinteger(L, flags); lua_setfield(L, -2, "flags");
    lua_pushboolean(L, (flags & 0x0400) != 0); lua_setfield(L, -2, "water");
    lua_pushboolean(L, (flags & 0x1000) != 0); lua_setfield(L, -2, "fire");
    lua_pushboolean(L, (flags & 0x40) != 0); lua_setfield(L, -2, "ready");
    lua_pushinteger(L, fg); lua_setfield(L, -2, "foreground");
    lua_pushinteger(L, fg); lua_setfield(L, -2, "item");
    lua_pushinteger(L, bg); lua_setfield(L, -2, "background");
    int collisionType = 0;
    bool isCollideable = false;
    if (fg > 0) {
        ItemInfoFull fi{};
        if (ItemDbInfo((uint32_t)fg, &fi)) {
            collisionType = fi.CollisionType;
            isCollideable = fi.CollisionType != 0 && fi.CollisionType != 2 &&
                            fi.CollisionType != 5 && fi.CollisionType != 12;
        } else {
            isCollideable = true;
        }
    }
    lua_pushboolean(L, isCollideable); lua_setfield(L, -2, "isCollideable");
    lua_pushinteger(L, collisionType); lua_setfield(L, -2, "collisionType");
    BotLuaPushTileFlags(L, flags);
    lua_setfield(L, -2, "getFlags");
}

void BotLuaPushNetAvatarTable(lua_State* L, const BotPlayerInfo& p)
{
    lua_createtable(L, 0, 18);
    lua_pushlstring(L, p.name.c_str(), p.name.size()); lua_setfield(L, -2, "name");
    lua_pushlstring(L, p.world.c_str(), p.world.size()); lua_setfield(L, -2, "world");
    lua_pushlstring(L, p.country.c_str(), p.country.size()); lua_setfield(L, -2, "country");
    lua_pushnumber(L, (lua_Number)p.x); lua_setfield(L, -2, "pos_x");
    lua_pushnumber(L, (lua_Number)p.y); lua_setfield(L, -2, "pos_y");
    lua_pushinteger(L, (lua_Integer)std::floor(p.x)); lua_setfield(L, -2, "tile_x");
    lua_pushinteger(L, (lua_Integer)std::floor(p.y)); lua_setfield(L, -2, "tile_y");
    lua_pushnumber(L, (lua_Number)p.sizeX); lua_setfield(L, -2, "size_x");
    lua_pushnumber(L, (lua_Number)p.sizeY); lua_setfield(L, -2, "size_y");
    lua_pushinteger(L, (lua_Integer)p.netId); lua_setfield(L, -2, "netid");
    lua_pushinteger(L, (lua_Integer)p.netId); lua_setfield(L, -2, "netId");
    lua_pushinteger(L, (lua_Integer)p.userId); lua_setfield(L, -2, "userid");
    lua_pushinteger(L, (lua_Integer)p.userId); lua_setfield(L, -2, "userID");
    lua_pushinteger(L, (lua_Integer)p.gems); lua_setfield(L, -2, "gems");
    lua_pushboolean(L, p.facingLeft); lua_setfield(L, -2, "facing_left");
    lua_pushboolean(L, p.facingLeft); lua_setfield(L, -2, "facing");
    lua_pushinteger(L, (lua_Integer)p.flags); lua_setfield(L, -2, "flags");
    lua_pushinteger(L, (lua_Integer)p.flags2); lua_setfield(L, -2, "flags2");
    lua_pushnumber(L, (lua_Number)p.x); lua_setfield(L, -2, "x");
    lua_pushnumber(L, (lua_Number)p.y); lua_setfield(L, -2, "y");
    lua_createtable(L, 0, 2);
    lua_pushinteger(L, (lua_Integer)std::floor(p.x)); lua_setfield(L, -2, "x");
    lua_pushinteger(L, (lua_Integer)std::floor(p.y)); lua_setfield(L, -2, "y");
    lua_setfield(L, -2, "pos");
    lua_pushinteger(L, p.hair); lua_setfield(L, -2, "hair");
    lua_pushinteger(L, p.shirt); lua_setfield(L, -2, "shirt");
    lua_pushinteger(L, p.pants); lua_setfield(L, -2, "pants");
    lua_pushinteger(L, p.feet); lua_setfield(L, -2, "feet");
    lua_pushinteger(L, p.face); lua_setfield(L, -2, "face");
    lua_pushinteger(L, p.hand); lua_setfield(L, -2, "hand");
    lua_pushinteger(L, p.back); lua_setfield(L, -2, "back");
    lua_pushinteger(L, p.mask); lua_setfield(L, -2, "mask");
    lua_pushinteger(L, p.necklace); lua_setfield(L, -2, "necklace");
    lua_pushinteger(L, p.ping); lua_setfield(L, -2, "ping");
    lua_pushinteger(L, p.punchId); lua_setfield(L, -2, "punchId");
    lua_pushinteger(L, p.gemsCollected); lua_setfield(L, -2, "gemsCollected");
    auto pushVec4 = [&](const char* name, const di::multibot::Vec4i& v) {
        lua_createtable(L, 0, 4);
        lua_pushinteger(L, v.x); lua_setfield(L, -2, "x");
        lua_pushinteger(L, v.y); lua_setfield(L, -2, "y");
        lua_pushinteger(L, v.z); lua_setfield(L, -2, "z");
        lua_pushinteger(L, v.w); lua_setfield(L, -2, "w");
        lua_setfield(L, -2, name);
    };
    pushVec4("skinColor", p.skinColor);
    pushVec4("quickSlot", p.quickSlot);
    lua_pushinteger(L, p.backpackSlot); lua_setfield(L, -2, "backpackSlot");
    lua_pushinteger(L, p.selectedItem); lua_setfield(L, -2, "selectedItem");
}

void BotLuaPushItemByIDTable(lua_State* L, int id, const ItemInfoFull& info)
{
    lua_createtable(L, 0, 32);
    lua_pushinteger(L, id); lua_setfield(L, -2, "id");
    lua_pushlstring(L, info.Name.c_str(), info.Name.size()); lua_setfield(L, -2, "name");
    lua_pushlstring(L, info.Name.c_str(), info.Name.size()); lua_setfield(L, -2, "description");
    lua_pushinteger(L, info.Type); lua_setfield(L, -2, "type");
    lua_pushstring(L, ItemDbTypeName(info.Type)); lua_setfield(L, -2, "typeName");
    lua_pushinteger(L, info.Material); lua_setfield(L, -2, "material");
    lua_pushstring(L, ItemDbMaterialName(info.Material)); lua_setfield(L, -2, "materialName");
    lua_pushlstring(L, info.Texture.c_str(), info.Texture.size()); lua_setfield(L, -2, "texture");
    lua_pushinteger(L, (lua_Integer)info.TextureHash); lua_setfield(L, -2, "textureHash");
    lua_pushinteger(L, info.VisualEffect); lua_setfield(L, -2, "visualEffect");
    lua_pushinteger(L, (lua_Integer)info.CookingTime); lua_setfield(L, -2, "cookingTime");
    lua_pushinteger(L, info.CoordX); lua_setfield(L, -2, "coordX");
    lua_pushinteger(L, info.CoordY); lua_setfield(L, -2, "coordY");
    lua_pushinteger(L, info.TextureType); lua_setfield(L, -2, "textureType");
    lua_pushstring(L, ItemDbTextureTypeName(info.TextureType)); lua_setfield(L, -2, "textureTypeName");
    lua_pushinteger(L, info.Stripey); lua_setfield(L, -2, "stripey");
    lua_pushinteger(L, info.CollisionType); lua_setfield(L, -2, "collisionType");
    lua_pushstring(L, ItemDbCollisionName(info.CollisionType)); lua_setfield(L, -2, "collisionName");
    lua_pushinteger(L, info.Health); lua_setfield(L, -2, "health");
    lua_pushinteger(L, (lua_Integer)info.ResetTime); lua_setfield(L, -2, "resetTime");
    lua_pushinteger(L, info.ClothingType); lua_setfield(L, -2, "clothingType");
    lua_pushstring(L, ItemDbClothingName(info.ClothingType)); lua_setfield(L, -2, "clothingName");
    lua_pushinteger(L, info.Rarity); lua_setfield(L, -2, "rarity");
    lua_pushinteger(L, info.MaxAmount); lua_setfield(L, -2, "maxAmount");
    lua_pushlstring(L, info.ExtraFile.c_str(), info.ExtraFile.size()); lua_setfield(L, -2, "extraFile");
    lua_pushinteger(L, (lua_Integer)info.AnimationTime); lua_setfield(L, -2, "animationTime");
    lua_pushinteger(L, (lua_Integer)info.GrowTime); lua_setfield(L, -2, "growTime");
    lua_pushinteger(L, (lua_Integer)info.Ingredient); lua_setfield(L, -2, "ingredient");
    lua_pushinteger(L, (lua_Integer)info.FxFlag); lua_setfield(L, -2, "fxFlag");
    lua_pushinteger(L, info.Flags); lua_setfield(L, -2, "flags");
    lua_pushboolean(L, info.Type == 8); lua_setfield(L, -2, "consumable");
    lua_pushboolean(L, info.Type == 20); lua_setfield(L, -2, "clothes");
    lua_pushboolean(L, (info.Flags & (1 << 13)) != 0); lua_setfield(L, -2, "foreground");
    lua_pushstring(L, ""); lua_setfield(L, -2, "texture_2");
    lua_createtable(L, 0, 2);
    lua_pushinteger(L, info.CoordX); lua_setfield(L, -2, "x");
    lua_pushinteger(L, info.CoordY); lua_setfield(L, -2, "y");
    lua_setfield(L, -2, "texturePos");
    lua_pushinteger(L, info.ClothingType); lua_setfield(L, -2, "clothType");
    lua_pushinteger(L, info.Material); lua_setfield(L, -2, "blockType");
    lua_pushinteger(L, info.Type); lua_setfield(L, -2, "actionType");
    lua_pushinteger(L, 0); lua_setfield(L, -2, "hitSoundType");
    lua_pushinteger(L, (lua_Integer)info.GrowTime); lua_setfield(L, -2, "growth");
}

bool BotLuaParseGamePacketTable(lua_State* L, int idx, GameUpdatePacket& p)
{
    if (!lua_istable(L, idx)) return false;
    int ai = lua_absindex(L, idx);
    auto firstInt = [&](std::initializer_list<const char*> keys, lua_Integer def) -> lua_Integer {
        for (const char* k : keys) {
            lua_getfield(L, ai, k);
            if (lua_isnumber(L, -1)) {
                lua_Integer v = (lua_Integer)lua_tointeger(L, -1);
                lua_pop(L, 1);
                return v;
            }
            lua_pop(L, 1);
        }
        return def;
    };
    auto firstNum = [&](std::initializer_list<const char*> keys, lua_Number def) -> lua_Number {
        for (const char* k : keys) {
            lua_getfield(L, ai, k);
            if (lua_isnumber(L, -1)) {
                lua_Number v = lua_tonumber(L, -1);
                lua_pop(L, 1);
                return v;
            }
            lua_pop(L, 1);
        }
        return def;
    };
    p.packetType = (uint8_t)firstInt({ "type" }, 0);
    p.objectType = (uint8_t)firstInt({ "padding1", "objtype", "obj_type", "dropped" }, 0);
    p.jumpCount = (uint8_t)firstInt({ "padding2", "count1" }, 0);
    p.animationType = (uint8_t)firstInt({ "padding3", "count2" }, 0);
    p.netId = (uint32_t)firstInt({ "netid", "net_id" }, 0xFFFFFFFFu);
    p.targetNetId = (int32_t)firstInt({ "secid", "secnetid", "snetid", "secondnetid", "second_netid", "item", "item_net_id", "object_id" }, 0);
    p.flags = (uint32_t)firstInt({ "state", "flags", "characterstate" }, 0);
    p.floatVariable = (float)firstNum({ "padding4", "float1", "float_var" }, 0.0);
    p.value = (uint32_t)firstInt({ "value", "int_data", "item_id" }, 0);
    p.vectorX = (float)firstNum({ "x", "pos_x" }, 0.0);
    p.vectorY = (float)firstNum({ "y", "pos_y" }, 0.0);
    p.vectorX2 = (float)firstNum({ "speedx", "xspeed", "x_speed", "pos2_x" }, 0.0);
    p.vectorY2 = (float)firstNum({ "speedy", "yspeed", "y_speed", "pos2_y" }, 0.0);
    bool hasP5 = false;
    uint32_t p5 = 0;
    for (const char* k : { "padding5", "pad5" }) {
        lua_getfield(L, ai, k);
        if (lua_isnumber(L, -1)) {
            p5 = (uint32_t)lua_tointeger(L, -1);
            hasP5 = true;
            lua_pop(L, 1);
            break;
        }
        lua_pop(L, 1);
    }
    if (hasP5) std::memcpy(&p.particleRotation, &p5, 4);
    else p.particleRotation = (float)firstNum({ "float2" }, 0.0);
    p.intX = (int32_t)firstInt({ "punchx", "px", "tx", "int_x", "tile_x" }, 0);
    p.intY = (int32_t)firstInt({ "punchy", "py", "ty", "int_y", "tile_y" }, 0);
    for (const char* k : { "extra", "payload", "bytes" }) {
        lua_getfield(L, ai, k);
        if (lua_isstring(L, -1)) {
            size_t len = 0;
            const char* s = lua_tolstring(L, -1, &len);
            p.extraData.assign(s, s + len);
            p.flags |= kFlagExtended;
            lua_pop(L, 1);
            break;
        }
        lua_pop(L, 1);
    }
    return true;
}

int BotLuaSendPacket(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) { lua_pushboolean(L, 0); return 1; }
    int type = 2;
    const char* text = nullptr;
    size_t len = 0;
    if (lua_isstring(L, 1) && !lua_isnumber(L, 1)) {
        text = lua_tolstring(L, 1, &len);
    } else if (lua_isnumber(L, 1) && lua_isstring(L, 2)) {
        type = static_cast<int>(lua_tointeger(L, 1));
        text = lua_tolstring(L, 2, &len);
    } else if (lua_isstring(L, 1) && lua_isnumber(L, 2)) {
        text = lua_tolstring(L, 1, &len);
        type = static_cast<int>(lua_tointeger(L, 2));
    }
    if (!text) { lua_pushboolean(L, 0); return 1; }
    rt->QueueText(type, std::string(text, len));
    lua_pushboolean(L, 1);
    return 1;
}

int BotLuaSendPacketRaw(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) { lua_pushboolean(L, 0); return 1; }
    int tableIdx = lua_istable(L, 1) ? 1 : ((lua_isboolean(L, 1) && lua_istable(L, 2)) ? 2 : 0);
    GameUpdatePacket pkt;
    if (!tableIdx || !BotLuaParseGamePacketTable(L, tableIdx, pkt)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    rt->QueueRaw(MakeGamePacket(pkt));
    lua_pushboolean(L, 1);
    return 1;
}

struct BotLuaVariant {
    int type = 2;
    float f = 0.0f;
    std::uint32_t u = 0;
    int i = 0;
    float vx = 0.0f;
    float vy = 0.0f;
    std::string s;
};

bool BotLuaReadVariant(lua_State* L, int idx, BotLuaVariant& out)
{
    int t = lua_type(L, idx);
    if (t == LUA_TNUMBER) {
        out.type = 1;
        out.f = static_cast<float>(lua_tonumber(L, idx));
        return true;
    }
    if (t == LUA_TSTRING) {
        size_t len = 0;
        const char* s = lua_tolstring(L, idx, &len);
        out.type = 2;
        out.s.assign(s ? s : "", len);
        return true;
    }
    if (t == LUA_TBOOLEAN) {
        out.type = 9;
        out.i = lua_toboolean(L, idx) ? 1 : 0;
        return true;
    }
    if (t == LUA_TTABLE) {
        int ai = lua_absindex(L, idx);
        lua_getfield(L, ai, "x");
        bool hasX = lua_isnumber(L, -1);
        float x = hasX ? static_cast<float>(lua_tonumber(L, -1)) : 0.0f;
        lua_pop(L, 1);
        lua_getfield(L, ai, "y");
        bool hasY = lua_isnumber(L, -1);
        float y = hasY ? static_cast<float>(lua_tonumber(L, -1)) : 0.0f;
        lua_pop(L, 1);
        if (hasX || hasY) {
            out.type = 3;
            out.vx = x;
            out.vy = y;
            return true;
        }
    }
    return false;
}

void BotLuaPutU32(std::vector<std::uint8_t>& out, std::uint32_t v)
{
    out.push_back(static_cast<std::uint8_t>(v & 0xff));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xff));
    out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xff));
    out.push_back(static_cast<std::uint8_t>((v >> 24) & 0xff));
}

void BotLuaPutU32At(std::vector<std::uint8_t>& out, std::size_t off, std::uint32_t v)
{
    out[off] = static_cast<std::uint8_t>(v & 0xff);
    out[off + 1] = static_cast<std::uint8_t>((v >> 8) & 0xff);
    out[off + 2] = static_cast<std::uint8_t>((v >> 16) & 0xff);
    out[off + 3] = static_cast<std::uint8_t>((v >> 24) & 0xff);
}

int BotLuaSendVariant(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) { lua_pushboolean(L, 0); return 1; }
    std::vector<BotLuaVariant> vars;
    std::uint32_t netId = 0xFFFFFFFFu;
    if (lua_istable(L, 1)) {
        lua_getfield(L, 1, "netid");
        if (lua_isnumber(L, -1)) netId = static_cast<std::uint32_t>(lua_tointeger(L, -1));
        lua_pop(L, 1);
        lua_getfield(L, 1, "netId");
        if (lua_isnumber(L, -1)) netId = static_cast<std::uint32_t>(lua_tointeger(L, -1));
        lua_pop(L, 1);
        lua_geti(L, 1, 0);
        BotLuaVariant v0;
        if (BotLuaReadVariant(L, -1, v0)) vars.push_back(v0);
        lua_pop(L, 1);
        for (int i = 1; ; ++i) {
            lua_geti(L, 1, i);
            if (lua_isnil(L, -1)) { lua_pop(L, 1); break; }
            BotLuaVariant v;
            if (BotLuaReadVariant(L, -1, v)) vars.push_back(v);
            lua_pop(L, 1);
        }
    } else {
        int n = lua_gettop(L);
        for (int i = 1; i <= n; ++i) {
            if (i > 1 && i == n && lua_type(L, i) == LUA_TNUMBER && !vars.empty()) {
                netId = static_cast<std::uint32_t>(lua_tointeger(L, i));
                continue;
            }
            BotLuaVariant v;
            if (BotLuaReadVariant(L, i, v)) vars.push_back(v);
        }
    }
    if (vars.empty()) { lua_pushboolean(L, 0); return 1; }
    std::vector<std::uint8_t> payload;
    payload.push_back(static_cast<std::uint8_t>(vars.size()));
    for (std::size_t i = 0; i < vars.size(); ++i) {
        payload.push_back(static_cast<std::uint8_t>(i));
        payload.push_back(static_cast<std::uint8_t>(vars[i].type));
        switch (vars[i].type) {
            case 1: {
                std::uint32_t u = 0;
                std::memcpy(&u, &vars[i].f, 4);
                BotLuaPutU32(payload, u);
                break;
            }
            case 2:
                BotLuaPutU32(payload, static_cast<std::uint32_t>(vars[i].s.size()));
                payload.insert(payload.end(), vars[i].s.begin(), vars[i].s.end());
                break;
            case 3: {
                std::uint32_t u = 0;
                std::memcpy(&u, &vars[i].vx, 4); BotLuaPutU32(payload, u);
                std::memcpy(&u, &vars[i].vy, 4); BotLuaPutU32(payload, u);
                break;
            }
            case 9: BotLuaPutU32(payload, static_cast<std::uint32_t>(vars[i].i)); break;
            default: BotLuaPutU32(payload, 0); break;
        }
    }
    std::vector<std::uint8_t> raw(4 + 56 + payload.size(), 0);
    raw[0] = 4;
    raw[4] = 1;
    BotLuaPutU32At(raw, 8, netId);
    BotLuaPutU32At(raw, 12, 0);
    BotLuaPutU32At(raw, 16, 8u);
    BotLuaPutU32At(raw, 24, 0xFFFFFFFFu);
    BotLuaPutU32At(raw, 4 + 52, static_cast<std::uint32_t>(payload.size()));
    std::memcpy(raw.data() + 4 + 56, payload.data(), payload.size());
    rt->QueueRaw(raw);
    lua_pushboolean(L, 1);
    return 1;
}

int BotLuaTileChange(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) { lua_pushboolean(L, 0); return 1; }
    int x = static_cast<int>(luaL_checkinteger(L, 1));
    int y = static_cast<int>(luaL_checkinteger(L, 2));
    int itemId = static_cast<int>(luaL_optinteger(L, 3, 18));
    float px = static_cast<float>(x) * 32.0f + 16.0f;
    float py = static_cast<float>(y) * 32.0f + 16.0f;
    {
        std::lock_guard<std::mutex> lk(rt->mu);
        if (rt->hasPos) {
            px = rt->posX;
            py = rt->posY;
        }
    }
    GameUpdatePacket pkt{};
    pkt.packetType = static_cast<std::uint8_t>(GamePacketType::TileChangeRequest);
    pkt.netId = 0xFFFFFFFFu;
    pkt.value = static_cast<std::uint32_t>(itemId);
    pkt.vectorX = px;
    pkt.vectorY = py;
    pkt.intX = x;
    pkt.intY = y;
    rt->QueueRaw(MakeGamePacket(pkt));
    lua_pushboolean(L, 1);
    return 1;
}

int BotLuaRequestCollect(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) { lua_pushboolean(L, 0); return 1; }
    int netId = static_cast<int>(luaL_checkinteger(L, 1));
    GameUpdatePacket pkt{};
    pkt.packetType = static_cast<std::uint8_t>(GamePacketType::ItemActivateObjectRequest);
    pkt.netId = 0xFFFFFFFFu;
    pkt.targetNetId = netId;
    pkt.value = static_cast<std::uint32_t>(netId);
    rt->QueueRaw(MakeGamePacket(pkt));
    lua_pushboolean(L, 1);
    return 1;
}

int BotLuaWarp(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    const char* world = luaL_checkstring(L, 1);
    if (!rt || !world || !*world) { lua_pushboolean(L, 0); return 1; }
    std::string target = world;
    if (lua_isinteger(L, 2)) {
        lua_Integer id = lua_tointeger(L, 2);
        if (id > 0) target += "|" + std::to_string((long long)id);
    } else if (lua_isstring(L, 2)) {
        const char* id = lua_tostring(L, 2);
        if (id && *id) target += "|" + std::string(id);
    }
    rt->RequestWarp(target);
    lua_pushboolean(L, 1);
    return 1;
}

int BotLuaGetInfo(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) { lua_pushnil(L); return 1; }
    std::lock_guard<std::mutex> lk(rt->mu);
    lua_newtable(L);
    lua_pushstring(L, rt->accountName.c_str()); lua_setfield(L, -2, "name");
    lua_pushstring(L, rt->growId.c_str()); lua_setfield(L, -2, "growid");
    lua_pushstring(L, rt->status.c_str()); lua_setfield(L, -2, "status");
    lua_pushstring(L, rt->world.c_str()); lua_setfield(L, -2, "world");
    lua_pushinteger(L, rt->gems); lua_setfield(L, -2, "gems");
    lua_pushinteger(L, rt->ping); lua_setfield(L, -2, "ping");
    lua_pushboolean(L, rt->inWorld); lua_setfield(L, -2, "inWorld");
    return 1;
}

int BotLuaGetWorld(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) { lua_pushnil(L); return 1; }
    BotLuaWorldSnapshot snap;
    BotLuaCopyWorld(rt, snap);
    lua_newtable(L);
    lua_pushstring(L, snap.worldName.c_str()); lua_setfield(L, -2, "name");
    lua_pushinteger(L, snap.w); lua_setfield(L, -2, "width");
    lua_pushinteger(L, snap.h); lua_setfield(L, -2, "height");
    lua_pushboolean(L, snap.inWorld); lua_setfield(L, -2, "inWorld");
    return 1;
}

int BotLuaGetLocal(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) { lua_pushnil(L); return 1; }
    BotLuaWorldSnapshot snap;
    BotLuaCopyWorld(rt, snap);
    BotPlayerInfo p;
    p.netId = snap.selfNetId;
    p.x = snap.hasPos ? snap.posX / 32.0f : (float)snap.localX;
    p.y = snap.hasPos ? snap.posY / 32.0f : (float)snap.localY;
    p.world = snap.worldName;
    p.sizeX = 1.0f;
    p.sizeY = 1.0f;
    {
        std::lock_guard<std::mutex> lk(rt->mu);
        p.name = rt->growId.empty() ? rt->accountName : rt->growId;
        p.gems = rt->gems;
        p.ping = rt->ping;
        for (const auto& pl : rt->players) {
            if (pl.netId && pl.netId == snap.selfNetId) {
                if (!pl.name.empty()) p.name = pl.name;
                if (!pl.country.empty()) p.country = pl.country;
                p.userId = pl.userId;
                if (pl.gems) p.gems = pl.gems;
                if (pl.sizeX > 0.0f) p.sizeX = pl.sizeX;
                if (pl.sizeY > 0.0f) p.sizeY = pl.sizeY;
                p.facingLeft = pl.facingLeft;
                p.flags = pl.flags;
                p.flags2 = pl.flags2;
                p.hair = pl.hair;
                p.shirt = pl.shirt;
                p.pants = pl.pants;
                p.feet = pl.feet;
                p.face = pl.face;
                p.hand = pl.hand;
                p.back = pl.back;
                p.mask = pl.mask;
                p.necklace = pl.necklace;
                if (pl.ping) p.ping = pl.ping;
                p.punchId = pl.punchId;
                p.gemsCollected = pl.gemsCollected;
                p.skinColor = pl.skinColor;
                p.quickSlot = pl.quickSlot;
                p.backpackSlot = pl.backpackSlot;
                p.selectedItem = pl.selectedItem;
                break;
            }
        }
    }
    BotLuaPushNetAvatarTable(L, p);
    return 1;
}

int BotLuaGetPos(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) return 0;
    std::lock_guard<std::mutex> lk(rt->mu);
    if (!rt->hasPos) return 0;
    lua_pushnumber(L, rt->posX / 32.0f);
    lua_pushnumber(L, rt->posY / 32.0f);
    return 2;
}

int BotLuaGetTile(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) { lua_pushnil(L); return 1; }
    BotLuaWorldSnapshot snap;
    BotLuaCopyWorld(rt, snap);
    if (lua_gettop(L) < 2) {
        lua_createtable(L, static_cast<int>(snap.tiles.size()), 0);
        for (std::size_t i = 0; i < snap.tiles.size(); ++i) {
            lua_pushinteger(L, snap.tiles[i]);
            lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
        }
        return 1;
    }
    int x = static_cast<int>(luaL_checkinteger(L, 1));
    int y = static_cast<int>(luaL_checkinteger(L, 2));
    int fg = 0, flag = 0, bg = 0;
    BotLuaSnapshotTile(snap, x, y, fg, flag, &bg);
    BotLuaPushTileTable(L, x, y, fg, bg, flag);
    return 1;
}

int BotLuaCheckTile(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) return 0;
    BotLuaWorldSnapshot snap;
    BotLuaCopyWorld(rt, snap);
    int x = static_cast<int>(luaL_checkinteger(L, 1));
    int y = static_cast<int>(luaL_checkinteger(L, 2));
    int fg = 0, flag = 0, bg = 0;
    if (!BotLuaSnapshotTile(snap, x, y, fg, flag, &bg)) return 0;
    lua_createtable(L, 0, 16);
    lua_pushinteger(L, x); lua_setfield(L, -2, "x");
    lua_pushinteger(L, y); lua_setfield(L, -2, "y");
    lua_pushinteger(L, fg); lua_setfield(L, -2, "fg");
    lua_pushinteger(L, fg); lua_setfield(L, -2, "foreground");
    lua_pushinteger(L, bg); lua_setfield(L, -2, "bg");
    lua_pushinteger(L, bg); lua_setfield(L, -2, "background");
    lua_pushinteger(L, 0); lua_setfield(L, -2, "parent");
    lua_pushinteger(L, flag); lua_setfield(L, -2, "flag");
    lua_pushinteger(L, flag); lua_setfield(L, -2, "flags");
    lua_pushboolean(L, fg > 0); lua_setfield(L, -2, "valid");
    lua_pushstring(L, ""); lua_setfield(L, -2, "label");
    lua_createtable(L, 0, 2);
    lua_pushinteger(L, x); lua_setfield(L, -2, "x");
    lua_pushinteger(L, y); lua_setfield(L, -2, "y");
    lua_setfield(L, -2, "pos");
    int collisionType = 0;
    bool isCollideable = false;
    if (fg > 0) {
        ItemInfoFull fi{};
        if (ItemDbInfo((uint32_t)fg, &fi)) {
            collisionType = fi.CollisionType;
            isCollideable = fi.CollisionType != 0 && fi.CollisionType != 2 &&
                            fi.CollisionType != 5 && fi.CollisionType != 12;
        } else {
            isCollideable = true;
        }
    }
    lua_pushboolean(L, isCollideable); lua_setfield(L, -2, "isCollideable");
    lua_pushinteger(L, collisionType); lua_setfield(L, -2, "collisionType");
    BotLuaPushTileFlags(L, flag);
    lua_setfield(L, -2, "getFlags");
    return 1;
}

int BotLuaSetTile(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) { lua_pushboolean(L, 0); return 1; }
    int x = static_cast<int>(luaL_checkinteger(L, 1));
    int y = static_cast<int>(luaL_checkinteger(L, 2));
    int id = static_cast<int>(luaL_checkinteger(L, 3));
    std::lock_guard<std::mutex> lk(rt->mu);
    if (x < 0 || y < 0 || x >= rt->worldWidth || y >= rt->worldHeight) {
        lua_pushboolean(L, 0);
        return 1;
    }
    std::size_t idx = (std::size_t)y * (std::size_t)rt->worldWidth + (std::size_t)x;
    if (idx >= rt->tiles.size()) { lua_pushboolean(L, 0); return 1; }
    rt->tiles[idx] = static_cast<std::uint16_t>(id);
    lua_pushboolean(L, 1);
    return 1;
}

int BotLuaGetTiles(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) { lua_newtable(L); return 1; }
    BotLuaWorldSnapshot snap;
    BotLuaCopyWorld(rt, snap);
    lua_createtable(L, 0, 0);
    int n = 0;
    for (int y = 0; y < snap.h; ++y) {
        for (int x = 0; x < snap.w; ++x) {
            int fg = 0, flag = 0, bg = 0;
            BotLuaSnapshotTile(snap, x, y, fg, flag, &bg);
            if (fg == 0 && flag == 0 && bg == 0) continue;
            BotLuaPushTileTable(L, x, y, fg, bg, flag);
            lua_rawseti(L, -2, ++n);
        }
    }
    return 1;
}

int BotLuaGetExtraTile(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) return 0;
    BotLuaWorldSnapshot snap;
    BotLuaCopyWorld(rt, snap);
    int x = static_cast<int>(luaL_checkinteger(L, 1));
    int y = static_cast<int>(luaL_checkinteger(L, 2));
    int fg = 0, flag = 0, bg = 0;
    if (!BotLuaSnapshotTile(snap, x, y, fg, flag, &bg)) return 0;
    BotTileExtraInfo info{};
    auto eit = snap.extras.find(y * snap.w + x);
    if (eit != snap.extras.end()) info = eit->second;
    if (info.type == 0) info.ready = (flag & 0x40) != 0;
    lua_createtable(L, 0, 24);
    lua_pushinteger(L, x); lua_setfield(L, -2, "x");
    lua_pushinteger(L, y); lua_setfield(L, -2, "y");
    lua_pushboolean(L, 1); lua_setfield(L, -2, "valid");
    lua_pushinteger(L, info.type); lua_setfield(L, -2, "type");
    lua_pushinteger(L, info.flags); lua_setfield(L, -2, "flags");
    lua_pushboolean(L, info.ready); lua_setfield(L, -2, "ready");
    lua_pushnumber(L, info.progress); lua_setfield(L, -2, "progress");
    lua_pushinteger(L, info.growth); lua_setfield(L, -2, "growth");
    lua_pushinteger(L, info.owner); lua_setfield(L, -2, "owner");
    lua_pushinteger(L, info.volume); lua_setfield(L, -2, "volume");
    lua_createtable(L, 0, (int)info.adminList.size());
    for (const auto& kv : info.adminList) {
        lua_pushinteger(L, kv.second);
        lua_seti(L, -2, kv.first);
    }
    lua_setfield(L, -2, "adminList");
    lua_pushinteger(L, info.lastUpdate); lua_setfield(L, -2, "lastUpdate");
    lua_pushinteger(L, info.fruitCount); lua_setfield(L, -2, "fruitCount");
    lua_pushinteger(L, fg); lua_setfield(L, -2, "foreground");
    lua_pushinteger(L, bg); lua_setfield(L, -2, "background");
    lua_pushinteger(L, 0); lua_setfield(L, -2, "parent");
    lua_pushinteger(L, flag); lua_setfield(L, -2, "flag");
    lua_pushinteger(L, 0); lua_setfield(L, -2, "lockParent");
    lua_pushlstring(L, info.label.c_str(), info.label.size()); lua_setfield(L, -2, "label");
    lua_pushlstring(L, info.padding1.c_str(), info.padding1.size()); lua_setfield(L, -2, "padding1");
    if (fg > 0) {
        ItemInfoFull fi{};
        if (ItemDbInfo((uint32_t)fg, &fi)) {
            lua_pushlstring(L, fi.Name.c_str(), fi.Name.size()); lua_setfield(L, -2, "itemName");
            lua_pushinteger(L, fi.Type); lua_setfield(L, -2, "itemType");
            lua_pushstring(L, ItemDbTypeName(fi.Type)); lua_setfield(L, -2, "typeName");
            lua_pushinteger(L, fi.ClothingType); lua_setfield(L, -2, "clothingType");
            lua_pushstring(L, ItemDbClothingName(fi.ClothingType)); lua_setfield(L, -2, "clothingName");
            lua_pushstring(L, ItemDbCollisionName(fi.CollisionType)); lua_setfield(L, -2, "collisionName");
            lua_pushboolean(L, fi.Type == 8); lua_setfield(L, -2, "consumable");
            lua_pushboolean(L, fi.Type == 20); lua_setfield(L, -2, "clothes");
            lua_pushlstring(L, fi.Texture.c_str(), fi.Texture.size()); lua_setfield(L, -2, "texture");
        }
    }
    return 1;
}

int BotLuaTileLabel(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (rt && lua_gettop(L) >= 2 && lua_isinteger(L, 1) && lua_isinteger(L, 2)) {
        int x = static_cast<int>(lua_tointeger(L, 1));
        int y = static_cast<int>(lua_tointeger(L, 2));
        BotLuaWorldSnapshot snap;
        BotLuaCopyWorld(rt, snap);
        auto it = snap.extras.find(y * snap.w + x);
        if (x >= 0 && y >= 0 && x < snap.w && y < snap.h && it != snap.extras.end()) {
            lua_pushlstring(L, it->second.label.c_str(), it->second.label.size());
            return 1;
        }
    }
    lua_pushstring(L, "");
    return 1;
}

int BotLuaScanWorld(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    lua_newtable(L);
    if (!rt) return 1;
    BotLuaWorldSnapshot snap;
    BotLuaCopyWorld(rt, snap);
    for (int id : snap.tiles) {
        if (id <= 0) continue;
        lua_pushinteger(L, id);
        lua_rawget(L, -2);
        int n = (int)lua_tointeger(L, -1);
        lua_pop(L, 1);
        lua_pushinteger(L, id);
        lua_pushinteger(L, n + 1);
        lua_rawset(L, -3);
    }
    return 1;
}

int BotLuaFindItem(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    int want = static_cast<int>(luaL_checkinteger(L, 1));
    lua_newtable(L);
    if (!rt) return 1;
    BotLuaWorldSnapshot snap;
    BotLuaCopyWorld(rt, snap);
    int n = 0;
    for (int y = 0; y < snap.h; ++y) {
        for (int x = 0; x < snap.w; ++x) {
            int fg = 0, flag = 0;
            BotLuaSnapshotTile(snap, x, y, fg, flag);
            if (fg != want) continue;
            lua_newtable(L);
            lua_pushinteger(L, x); lua_setfield(L, -2, "x");
            lua_pushinteger(L, y); lua_setfield(L, -2, "y");
            lua_rawseti(L, -2, ++n);
        }
    }
    return 1;
}

int BotLuaArrowToItem(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) return 0;
    int want = static_cast<int>(luaL_checkinteger(L, 1));
    BotLuaWorldSnapshot snap;
    BotLuaCopyWorld(rt, snap);
    int sx = snap.hasPos ? (int)std::floor(snap.posX / 32.0f) : snap.localX;
    int sy = snap.hasPos ? (int)std::floor(snap.posY / 32.0f) : snap.localY;
    int bestX = -1, bestY = -1, bestD = 0x7fffffff;
    for (int y = 0; y < snap.h; ++y) {
        for (int x = 0; x < snap.w; ++x) {
            int fg = 0, flag = 0;
            BotLuaSnapshotTile(snap, x, y, fg, flag);
            if (fg != want) continue;
            int d = std::abs(x - sx) + std::abs(y - sy);
            if (d < bestD) { bestD = d; bestX = x; bestY = y; }
        }
    }
    if (bestX < 0) return 0;
    lua_createtable(L, 0, 5);
    lua_pushinteger(L, bestX - sx); lua_setfield(L, -2, "dx");
    lua_pushinteger(L, bestY - sy); lua_setfield(L, -2, "dy");
    lua_pushinteger(L, bestD); lua_setfield(L, -2, "distance");
    lua_pushinteger(L, bestX); lua_setfield(L, -2, "x");
    lua_pushinteger(L, bestY); lua_setfield(L, -2, "y");
    return 1;
}

int BotLuaExportWorld(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) { lua_pushboolean(L, 0); return 1; }
    const char* path = luaL_optstring(L, 1, "world.map");
    BotLuaWorldSnapshot snap;
    BotLuaCopyWorld(rt, snap);
    if (snap.w <= 0 || snap.h <= 0) { lua_pushboolean(L, 0); return 1; }
    FILE* f = nullptr;
    if (fopen_s(&f, path, "wb") != 0 || !f) { lua_pushboolean(L, 0); return 1; }
    char header[128];
    _snprintf_s(header, sizeof(header), _TRUNCATE, "DeepInternal-world 1 %d %d\n", snap.w, snap.h);
    fwrite(header, 1, strlen(header), f);
    std::string row;
    row.reserve((size_t)snap.w * 7);
    for (int y = 0; y < snap.h; ++y) {
        row.clear();
        for (int x = 0; x < snap.w; ++x) {
            int fg = 0, flag = 0;
            BotLuaSnapshotTile(snap, x, y, fg, flag);
            if (x > 0) row.push_back(' ');
            char tmp[16];
            int len = _snprintf_s(tmp, sizeof(tmp), _TRUNCATE, "%d", fg);
            if (len > 0) row.append(tmp, (size_t)len);
        }
        row.push_back('\n');
        fwrite(row.data(), 1, row.size(), f);
    }
    fclose(f);
    rt->Log("World exported to " + std::string(path));
    lua_pushboolean(L, 1);
    return 1;
}

int BotLuaGetInventory(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    std::map<int, int> inv;
    if (rt) {
        std::lock_guard<std::mutex> lk(rt->mu);
        inv = rt->inventory;
    }
    lua_createtable(L, (int)inv.size(), 0);
    int n = 0;
    for (const auto& it : inv) {
        if (it.first <= 0 || it.second <= 0) continue;
        lua_newtable(L);
        lua_pushinteger(L, it.first); lua_setfield(L, -2, "id");
        lua_pushinteger(L, it.second); lua_setfield(L, -2, "count");
        lua_pushinteger(L, it.second); lua_setfield(L, -2, "amount");
        lua_pushinteger(L, n); lua_setfield(L, -2, "slot");
        lua_rawseti(L, -2, ++n);
    }
    return 1;
}

int BotLuaGetItemCount(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    int id = static_cast<int>(luaL_checkinteger(L, 1));
    int n = 0;
    if (rt) {
        std::lock_guard<std::mutex> lk(rt->mu);
        auto it = rt->inventory.find(id);
        if (it != rt->inventory.end()) n = it->second;
    }
    lua_pushinteger(L, n);
    return 1;
}

int BotLuaGetItemByID(lua_State* L)
{
    int id = static_cast<int>(luaL_checkinteger(L, 1));
    ItemInfoFull info{};
    if (!ItemDbInfo((uint32_t)id, &info)) return 0;
    BotLuaPushItemByIDTable(L, id, info);
    return 1;
}

int BotLuaGetItemInfo(lua_State* L)
{
    int id = static_cast<int>(luaL_checkinteger(L, 1));
    ItemInfoFull info{};
    if (!ItemDbInfo((uint32_t)id, &info)) { lua_pushnil(L); return 1; }
    lua_createtable(L, 0, 16);
    lua_pushinteger(L, id); lua_setfield(L, -2, "id");
    lua_pushlstring(L, info.Name.c_str(), info.Name.size()); lua_setfield(L, -2, "name");
    lua_pushlstring(L, info.Name.c_str(), info.Name.size()); lua_setfield(L, -2, "description");
    lua_pushinteger(L, info.Type); lua_setfield(L, -2, "item_type");
    lua_pushinteger(L, info.Type); lua_setfield(L, -2, "type");
    lua_pushinteger(L, (lua_Integer)info.GrowTime); lua_setfield(L, -2, "growth");
    lua_pushinteger(L, (lua_Integer)info.GrowTime); lua_setfield(L, -2, "growTime");
    lua_pushinteger(L, info.Rarity); lua_setfield(L, -2, "rarity");
    lua_pushinteger(L, info.MaxAmount); lua_setfield(L, -2, "size");
    lua_pushinteger(L, info.MaxAmount); lua_setfield(L, -2, "maxAmount");
    lua_pushinteger(L, info.CollisionType); lua_setfield(L, -2, "collisionType");
    lua_pushstring(L, ItemDbCollisionName(info.CollisionType)); lua_setfield(L, -2, "collisionName");
    lua_pushinteger(L, info.Material); lua_setfield(L, -2, "material");
    lua_pushinteger(L, info.VisualEffect); lua_setfield(L, -2, "visualEffect");
    lua_pushlstring(L, info.Texture.c_str(), info.Texture.size()); lua_setfield(L, -2, "texture");
    lua_pushstring(L, ""); lua_setfield(L, -2, "texture_2");
    lua_pushinteger(L, info.Flags); lua_setfield(L, -2, "flags");
    lua_createtable(L, 0, 2);
    lua_pushinteger(L, info.CoordX); lua_setfield(L, -2, "x");
    lua_pushinteger(L, info.CoordY); lua_setfield(L, -2, "y");
    lua_setfield(L, -2, "texturePos");
    lua_pushinteger(L, info.ClothingType); lua_setfield(L, -2, "clothType");
    lua_pushinteger(L, info.Material); lua_setfield(L, -2, "blockType");
    lua_pushinteger(L, info.Type); lua_setfield(L, -2, "actionType");
    lua_pushinteger(L, 0); lua_setfield(L, -2, "hitSoundType");
    return 1;
}

int BotLuaGetItemByName(lua_State* L)
{
    const char* s = luaL_checkstring(L, 1);
    if (!s || !*s) return 0;
    uint32_t id = 0;
    if (!ItemDbId(s, &id)) {
        auto res = ItemDbSearch(s, 1);
        if (res.empty()) return 0;
        id = res[0].first;
    }
    ItemInfoFull info{};
    if (!ItemDbInfo(id, &info)) return 0;
    BotLuaPushItemByIDTable(L, (int)id, info);
    return 1;
}

int BotLuaItemName(lua_State* L)
{
    int id = static_cast<int>(luaL_checkinteger(L, 1));
    std::string name;
    if (!ItemDbName((uint32_t)id, &name)) return 0;
    lua_pushlstring(L, name.c_str(), name.size());
    return 1;
}

int BotLuaItemId(lua_State* L)
{
    const char* s = luaL_checkstring(L, 1);
    uint32_t id = 0;
    if (!ItemDbId(s, &id)) return 0;
    lua_pushinteger(L, id);
    return 1;
}

int BotLuaItemSearch(lua_State* L)
{
    const char* s = luaL_checkstring(L, 1);
    int max = static_cast<int>(luaL_optinteger(L, 2, 25));
    auto res = ItemDbSearch(s, max);
    lua_createtable(L, 0, (int)res.size());
    int n = 0;
    for (auto& r : res) {
        lua_newtable(L);
        lua_pushinteger(L, r.first); lua_setfield(L, -2, "id");
        lua_pushlstring(L, r.second.c_str(), r.second.size()); lua_setfield(L, -2, "name");
        lua_rawseti(L, -2, ++n);
    }
    return 1;
}

int BotLuaIsSolid(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    int x = static_cast<int>(luaL_checkinteger(L, 1));
    int y = static_cast<int>(luaL_checkinteger(L, 2));
    bool solid = false;
    if (rt) {
        BotLuaWorldSnapshot snap;
        BotLuaCopyWorld(rt, snap);
        int fg = 0, flag = 0;
        if (BotLuaSnapshotTile(snap, x, y, fg, flag)) solid = BotLuaIsSolidItem(fg);
    }
    lua_pushboolean(L, solid);
    return 1;
}

int BotLuaGetPlayerlist(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    std::vector<BotPlayerInfo> players;
    if (rt) {
        std::lock_guard<std::mutex> lk(rt->mu);
        players = rt->players;
    }
    lua_createtable(L, 0, (int)players.size());
    int n = 0;
    for (const auto& p : players) {
        if (p.name.empty()) continue;
        lua_pushlstring(L, p.name.c_str(), p.name.size());
        lua_rawseti(L, -2, ++n);
    }
    return 1;
}

int BotLuaGetPlayers(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    std::vector<BotPlayerInfo> players;
    if (rt) {
        std::lock_guard<std::mutex> lk(rt->mu);
        players = rt->players;
    }
    lua_createtable(L, 0, (int)players.size());
    int n = 0;
    for (const auto& p : players) {
        BotLuaPushNetAvatarTable(L, p);
        lua_rawseti(L, -2, ++n);
    }
    return 1;
}

int BotLuaGetPlayerByNetID(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    int netId = static_cast<int>(luaL_checkinteger(L, 1));
    if (!rt) return 0;
    std::lock_guard<std::mutex> lk(rt->mu);
    for (const auto& p : rt->players) {
        if ((uint32_t)p.netId == (uint32_t)netId) {
            BotLuaPushNetAvatarTable(L, p);
            return 1;
        }
    }
    return 0;
}

int BotLuaGetPlayerNameByNetId(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    int netId = static_cast<int>(luaL_checkinteger(L, 1));
    std::string name;
    if (rt) {
        std::lock_guard<std::mutex> lk(rt->mu);
        for (const auto& p : rt->players) {
            if ((uint32_t)p.netId == (uint32_t)netId) { name = p.name; break; }
        }
    }
    lua_pushlstring(L, name.c_str(), name.size());
    return 1;
}

int BotLuaGetObjects(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    std::vector<BotDropInfo> drops;
    if (rt) {
        std::lock_guard<std::mutex> lk(rt->mu);
        drops = rt->drops;
    }
    lua_createtable(L, (int)drops.size(), 0);
    for (std::size_t i = 0; i < drops.size(); ++i) {
        const auto& d = drops[i];
        lua_newtable(L);
        lua_pushinteger(L, d.itemId); lua_setfield(L, -2, "id");
        lua_pushinteger(L, (lua_Integer)d.netId); lua_setfield(L, -2, "oid");
        lua_pushinteger(L, d.x); lua_setfield(L, -2, "pos_x");
        lua_pushinteger(L, d.y); lua_setfield(L, -2, "pos_y");
        lua_pushinteger(L, d.amount); lua_setfield(L, -2, "count");
        lua_pushinteger(L, d.amount); lua_setfield(L, -2, "amount");
        lua_pushinteger(L, d.flags); lua_setfield(L, -2, "flags");
        lua_createtable(L, 0, 2);
        lua_pushinteger(L, d.x); lua_setfield(L, -2, "x");
        lua_pushinteger(L, d.y); lua_setfield(L, -2, "y");
        lua_setfield(L, -2, "pos");
        lua_rawseti(L, -2, (lua_Integer)i + 1);
    }
    return 1;
}

int BotLuaGetWorldObject(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    std::vector<BotDropInfo> drops;
    if (rt) {
        std::lock_guard<std::mutex> lk(rt->mu);
        drops = rt->drops;
    }
    lua_createtable(L, (int)drops.size(), 0);
    for (std::size_t i = 0; i < drops.size(); ++i) {
        const auto& d = drops[i];
        lua_newtable(L);
        lua_pushinteger(L, d.itemId); lua_setfield(L, -2, "id");
        lua_pushinteger(L, (lua_Integer)d.netId); lua_setfield(L, -2, "oid");
        lua_pushinteger(L, d.amount); lua_setfield(L, -2, "amount");
        lua_pushinteger(L, d.flags); lua_setfield(L, -2, "flags");
        lua_newtable(L);
        lua_pushinteger(L, d.x); lua_setfield(L, -2, "x");
        lua_pushinteger(L, d.y); lua_setfield(L, -2, "y");
        lua_setfield(L, -2, "pos");
        lua_rawseti(L, -2, (lua_Integer)i + 1);
    }
    return 1;
}

int BotLuaGetNpc(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    std::vector<BotNpcInfo> npcs;
    if (rt) {
        std::lock_guard<std::mutex> lk(rt->mu);
        npcs = rt->npcs;
    }
    lua_createtable(L, (int)npcs.size(), 0);
    for (std::size_t i = 0; i < npcs.size(); ++i) {
        const auto& n = npcs[i];
        lua_newtable(L);
        lua_pushinteger(L, n.id); lua_setfield(L, -2, "id");
        lua_pushinteger(L, n.type); lua_setfield(L, -2, "type");
        lua_pushinteger(L, n.lastUpdate); lua_setfield(L, -2, "lastUpdate");
        lua_pushinteger(L, n.velocity); lua_setfield(L, -2, "velocity");
        lua_createtable(L, 0, 2);
        lua_pushinteger(L, n.currentX); lua_setfield(L, -2, "x");
        lua_pushinteger(L, n.currentY); lua_setfield(L, -2, "y");
        lua_setfield(L, -2, "current");
        lua_createtable(L, 0, 2);
        lua_pushinteger(L, n.targetX); lua_setfield(L, -2, "x");
        lua_pushinteger(L, n.targetY); lua_setfield(L, -2, "y");
        lua_setfield(L, -2, "target");
        lua_rawseti(L, -2, (lua_Integer)i + 1);
    }
    return 1;
}

int BotLuaGetPing(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    int ping = 0;
    if (rt) {
        std::lock_guard<std::mutex> lk(rt->mu);
        ping = rt->ping;
    }
    lua_pushinteger(L, ping);
    return 1;
}

int BotLuaEntranceCheck(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    BotLuaWorldSnapshot snap;
    if (rt) BotLuaCopyWorld(rt, snap);
    lua_createtable(L, 0, 3);
    lua_pushboolean(L, snap.inWorld);
    lua_setfield(L, -2, "inWorld");
    lua_pushinteger(L, snap.w); lua_setfield(L, -2, "width");
    lua_pushinteger(L, snap.h); lua_setfield(L, -2, "height");
    return 1;
}

void BotLuaScreenSize(int& w, int& h)
{
    w = GetSystemMetrics(SM_CXSCREEN);
    h = GetSystemMetrics(SM_CYSCREEN);
    if (w <= 0) w = 1280;
    if (h <= 0) h = 720;
}

int BotLuaGetScreenSize(lua_State* L)
{
    int w = 0, h = 0;
    BotLuaScreenSize(w, h);
    lua_createtable(L, 0, 2);
    lua_pushinteger(L, w); lua_setfield(L, -2, "w");
    lua_pushinteger(L, h); lua_setfield(L, -2, "h");
    return 1;
}

int BotLuaGetCamera(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) return 0;
    float px = 0.0f, py = 0.0f;
    int zoom = 100;
    bool hasPos = false;
    {
        std::lock_guard<std::mutex> lk(rt->mu);
        hasPos = rt->hasPos;
        px = rt->posX;
        py = rt->posY;
        zoom = rt->cameraZoom;
    }
    if (!hasPos) return 0;
    lua_createtable(L, 0, 3);
    lua_pushnumber(L, px); lua_setfield(L, -2, "x");
    lua_pushnumber(L, py); lua_setfield(L, -2, "y");
    lua_pushinteger(L, zoom); lua_setfield(L, -2, "zoom");
    return 1;
}

int BotLuaSetCamera(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) { lua_pushboolean(L, 0); return 1; }
    int zoom = static_cast<int>(luaL_checknumber(L, 1));
    if (zoom < 1) zoom = 1;
    if (zoom > 1000) zoom = 1000;
    {
        std::lock_guard<std::mutex> lk(rt->mu);
        rt->cameraZoom = zoom;
    }
    lua_pushboolean(L, 1);
    return 1;
}

int BotLuaWorldToScreen(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) return 0;
    float wx = static_cast<float>(luaL_checknumber(L, 1));
    float wy = static_cast<float>(luaL_checknumber(L, 2));
    float px = 0.0f, py = 0.0f;
    int zoom = 100;
    bool hasPos = false;
    {
        std::lock_guard<std::mutex> lk(rt->mu);
        hasPos = rt->hasPos;
        px = rt->posX;
        py = rt->posY;
        zoom = rt->cameraZoom;
    }
    if (!hasPos) return 0;
    int sw = 0, sh = 0;
    BotLuaScreenSize(sw, sh);
    double scale = (double)zoom / 100.0;
    if (scale <= 0.01) scale = 1.0;
    lua_createtable(L, 0, 2);
    lua_pushnumber(L, (wx - px) * scale + sw * 0.5);
    lua_setfield(L, -2, "x");
    lua_pushnumber(L, (wy - py) * scale + sh * 0.5);
    lua_setfield(L, -2, "y");
    return 1;
}

int BotLuaGetTouchAtWorldPos(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) return 0;
    int x = static_cast<int>(luaL_checkinteger(L, 1));
    int y = static_cast<int>(luaL_checkinteger(L, 2));
    BotLuaWorldSnapshot snap;
    BotLuaCopyWorld(rt, snap);
    int fg = 0, flag = 0;
    if (!BotLuaSnapshotTile(snap, x, y, fg, flag)) return 0;
    lua_createtable(L, 0, 4);
    lua_pushinteger(L, x); lua_setfield(L, -2, "x");
    lua_pushinteger(L, y); lua_setfield(L, -2, "y");
    lua_pushinteger(L, fg); lua_setfield(L, -2, "tile");
    lua_pushboolean(L, BotLuaTouchSolidItem(fg)); lua_setfield(L, -2, "solid");
    return 1;
}

int BotLuaGetTouchAtScreenPos(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) return 0;
    int sx = static_cast<int>(luaL_checkinteger(L, 1));
    int sy = static_cast<int>(luaL_checkinteger(L, 2));
    float px = 0.0f, py = 0.0f;
    int zoom = 100;
    bool hasPos = false;
    {
        std::lock_guard<std::mutex> lk(rt->mu);
        hasPos = rt->hasPos;
        px = rt->posX;
        py = rt->posY;
        zoom = rt->cameraZoom;
    }
    if (!hasPos) return 0;
    int sw = 0, sh = 0;
    BotLuaScreenSize(sw, sh);
    double scale = (double)zoom / 100.0;
    if (scale <= 0.01) scale = 1.0;
    int wx = (int)(((sx - sw * 0.5) / scale + px) / 32.0f);
    int wy = (int)(((sy - sh * 0.5) / scale + py) / 32.0f);
    BotLuaWorldSnapshot snap;
    BotLuaCopyWorld(rt, snap);
    int fg = 0, flag = 0;
    if (!BotLuaSnapshotTile(snap, wx, wy, fg, flag)) return 0;
    lua_createtable(L, 0, 4);
    lua_pushinteger(L, wx); lua_setfield(L, -2, "x");
    lua_pushinteger(L, wy); lua_setfield(L, -2, "y");
    lua_pushinteger(L, fg); lua_setfield(L, -2, "tile");
    lua_pushboolean(L, BotLuaTouchSolidItem(fg)); lua_setfield(L, -2, "solid");
    return 1;
}

bool BotLuaFindPath(const BotLuaWorldSnapshot& snap, int tx, int ty, std::vector<std::pair<int, int>>& path)
{
    path.clear();
    int sx = snap.localX;
    int sy = snap.localY;
    if (snap.w <= 0 || snap.h <= 0) return false;
    if (sx < 0 || sy < 0 || sx >= snap.w || sy >= snap.h) return false;
    if (tx < 0 || ty < 0 || tx >= snap.w || ty >= snap.h) return false;
    if (sx == tx && sy == ty) return true;
    std::size_t total = (std::size_t)snap.w * (std::size_t)snap.h;
    if (total == 0 || total > 25000000ULL) return false;
    int start = sy * snap.w + sx;
    int goal = ty * snap.w + tx;
    std::vector<int32_t> prev(total, -2);
    prev[start] = -1;
    std::deque<int> q;
    q.push_back(start);
    static const int DX[4] = { 1, -1, 0, 0 };
    static const int DY[4] = { 0, 0, 1, -1 };
    bool found = false;
    while (!q.empty()) {
        int cur = q.front();
        q.pop_front();
        int cx = cur % snap.w;
        int cy = cur / snap.w;
        for (int d = 0; d < 4; ++d) {
            int nx = cx + DX[d];
            int ny = cy + DY[d];
            if (nx < 0 || ny < 0 || nx >= snap.w || ny >= snap.h) continue;
            int ni = ny * snap.w + nx;
            if (prev[ni] != -2) continue;
            int fg = 0, flag = 0;
            BotLuaSnapshotTile(snap, nx, ny, fg, flag);
            if (!(nx == tx && ny == ty) && BotLuaIsSolidItem(fg)) continue;
            prev[ni] = cur;
            if (ni == goal) { found = true; q.clear(); break; }
            q.push_back(ni);
        }
        if (found) break;
    }
    if (!found) return false;
    std::vector<int> chain;
    for (int cur = goal; cur != -1; cur = prev[cur]) chain.push_back(cur);
    for (int i = (int)chain.size() - 2; i >= 0; --i) {
        path.push_back({ chain[i] % snap.w, chain[i] / snap.w });
    }
    return true;
}

int BotLuaPathFind(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    int x = static_cast<int>(luaL_checkinteger(L, 1));
    int y = static_cast<int>(luaL_checkinteger(L, 2));
    std::vector<std::pair<int, int>> path;
    bool ok = false;
    if (rt) {
        BotLuaWorldSnapshot snap;
        BotLuaCopyWorld(rt, snap);
        ok = BotLuaFindPath(snap, x, y, path);
        if (ok && !path.empty()) rt->RequestMovePath(path);
    }
    lua_createtable(L, 0, ok ? (int)path.size() : 0);
    if (ok) {
        int n = 0;
        for (auto& p : path) {
            lua_newtable(L);
            lua_pushinteger(L, p.first); lua_setfield(L, -2, "x");
            lua_pushinteger(L, p.second); lua_setfield(L, -2, "y");
            lua_rawseti(L, -2, ++n);
        }
    }
    return 1;
}

int BotLuaCheckPathFind(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    int x = static_cast<int>(luaL_checkinteger(L, 1));
    int y = static_cast<int>(luaL_checkinteger(L, 2));
    bool ok = false;
    if (rt) {
        BotLuaWorldSnapshot snap;
        BotLuaCopyWorld(rt, snap);
        std::vector<std::pair<int, int>> path;
        ok = BotLuaFindPath(snap, x, y, path);
    }
    lua_pushboolean(L, ok);
    return 1;
}

std::string BotLuaSanitizeField(const char* s)
{
    std::string out = s ? s : "";
    for (auto& c : out) {
        if (c == '\n' || c == '\r' || c == '|') c = ' ';
    }
    return out;
}

int BotLuaDropOrTrash(lua_State* L, bool trash)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) { lua_pushboolean(L, 0); return 1; }
    int id = static_cast<int>(luaL_checkinteger(L, 1));
    int count = static_cast<int>(luaL_optinteger(L, 2, 1));
    if (id <= 0 || count <= 0) { lua_pushboolean(L, 0); return 1; }
    {
        std::lock_guard<std::mutex> lk(rt->mu);
        rt->pendingDialog = trash ? BotPendingDialog::Trash : BotPendingDialog::Drop;
        rt->pendingItemId = (uint32_t)id;
        rt->pendingCount = (uint32_t)count;
    }
    char body[128];
    std::snprintf(body, sizeof(body), "action|%s\n|itemID|%d\n", trash ? "trash" : "drop", id);
    rt->QueueText(2, body);
    lua_pushboolean(L, 1);
    return 1;
}

int BotLuaDropItem(lua_State* L) { return BotLuaDropOrTrash(L, false); }
int BotLuaTrashItem(lua_State* L) { return BotLuaDropOrTrash(L, true); }

int BotLuaRespawn(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) { lua_pushboolean(L, 0); return 1; }
    rt->QueueText(2, "action|respawn\n");
    lua_pushboolean(L, 1);
    return 1;
}

int BotLuaSay(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) { lua_pushboolean(L, 0); return 1; }
    const char* text = luaL_checkstring(L, 1);
    std::string clean = BotLuaSanitizeField(text);
    if (clean.empty()) { lua_pushboolean(L, 0); return 1; }
    rt->QueueText(2, "action|input\n|text|" + clean + "\n");
    lua_pushboolean(L, 1);
    return 1;
}

int BotLuaAcceptAccess(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) { lua_pushboolean(L, 0); return 1; }
    uint32_t netId = 0;
    {
        std::lock_guard<std::mutex> lk(rt->mu);
        netId = rt->selfNetId;
        if (!netId) { lua_pushboolean(L, 0); return 1; }
        rt->pendingDialog = BotPendingDialog::AccessLock;
        rt->pendingItemId = 0;
        rt->pendingCount = 1;
    }
    char body[128];
    std::snprintf(body, sizeof(body), "action|wrench\n|netid|%u\n", netId);
    rt->QueueText(2, body);
    lua_pushboolean(L, 1);
    return 1;
}

bool* BotLuaAutomationFlag(BotRuntime* rt, const char* name)
{
    if (!rt || !name) return nullptr;
    if (!_stricmp(name, "Auto Farm")) return &rt->automation.autoFarm;
    if (!_stricmp(name, "Auto Collect")) return &rt->automation.autoCollect;
    if (!_stricmp(name, "Anti Take Gems")) return &rt->automation.antiTakeGems;
    if (!_stricmp(name, "Anti Ghost")) return &rt->automation.antiGhost;
    if (!_stricmp(name, "Path Finder")) return &rt->automation.pathFinder;
    return nullptr;
}

int BotLuaToggleCheat(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) { lua_pushboolean(L, 0); return 1; }
    const char* name = luaL_checkstring(L, 1);
    std::lock_guard<std::mutex> lk(rt->mu);
    bool* flag = BotLuaAutomationFlag(rt, name);
    if (!flag) { lua_pushboolean(L, 0); return 1; }
    bool want = lua_isboolean(L, 2) ? lua_toboolean(L, 2) != 0 : !*flag;
    *flag = want;
    lua_pushboolean(L, want);
    return 1;
}

int BotLuaGetCheat(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) { lua_pushboolean(L, 0); return 1; }
    const char* name = luaL_checkstring(L, 1);
    std::lock_guard<std::mutex> lk(rt->mu);
    bool* flag = BotLuaAutomationFlag(rt, name);
    if (!flag) { lua_pushboolean(L, 0); return 1; }
    lua_pushboolean(L, *flag);
    return 1;
}

int BotLuaCantTakeGems(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) { lua_pushboolean(L, 0); return 1; }
    std::lock_guard<std::mutex> lk(rt->mu);
    bool want = lua_isboolean(L, 1) ? lua_toboolean(L, 1) != 0 : !rt->automation.antiTakeGems;
    rt->automation.antiTakeGems = want;
    lua_pushboolean(L, want);
    return 1;
}

int BotLuaCantTakeItem(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) { lua_pushboolean(L, 0); return 1; }
    int id = static_cast<int>(luaL_checkinteger(L, 1));
    bool want = lua_isboolean(L, 2) ? lua_toboolean(L, 2) != 0 : true;
    std::lock_guard<std::mutex> lk(rt->mu);
    auto it = std::find(rt->cantTakeItems.begin(), rt->cantTakeItems.end(), id);
    if (want && it == rt->cantTakeItems.end()) rt->cantTakeItems.push_back(id);
    else if (!want && it != rt->cantTakeItems.end()) rt->cantTakeItems.erase(it);
    lua_pushboolean(L, want);
    return 1;
}

int BotLuaEditToggle(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    const char* module = luaL_optstring(L, 1, "");
    bool want = lua_isboolean(L, 2) ? lua_toboolean(L, 2) != 0 : true;
    if (!rt) { lua_pushboolean(L, 0); return 1; }
    const char* mapped = nullptr;
    if (!_stricmp(module, "autocollect")) mapped = "Auto Collect";
    else if (!_stricmp(module, "autofarm")) mapped = "Auto Farm";
    else if (!_stricmp(module, "antitakegems")) mapped = "Anti Take Gems";
    else if (!_stricmp(module, "antighost")) mapped = "Anti Ghost";
    if (mapped) {
        std::lock_guard<std::mutex> lk(rt->mu);
        bool* flag = BotLuaAutomationFlag(rt, mapped);
        if (flag) *flag = want;
        lua_pushboolean(L, flag ? *flag : false);
        return 1;
    }
    lua_pushboolean(L, 0);
    return 1;
}

int BotLuaGetCurrentTimeInternal(lua_State* L)
{
    lua_pushinteger(L, (lua_Integer)GetTickCount64());
    int sw = 0, sh = 0;
    BotLuaScreenSize(sw, sh);
    lua_pushinteger(L, sw);
    lua_pushinteger(L, sh);
    return 3;
}

int BotLuaGetCachePath(lua_State* L)
{
    char buf[MAX_PATH] = { 0 };
    DWORD n = GetEnvironmentVariableA("LOCALAPPDATA", buf, sizeof(buf));
    std::string p = n ? (std::string(buf) + "\\Growtopia\\cache") : std::string("cache");
    lua_pushlstring(L, p.c_str(), p.size());
    return 1;
}

int BotLuaCheckPath(lua_State* L)
{
    const char* p = luaL_checkstring(L, 1);
    DWORD attr = GetFileAttributesA(p);
    bool ok = attr != INVALID_FILE_ATTRIBUTES;
    lua_pushboolean(L, ok);
    if (ok) lua_pushboolean(L, (attr & FILE_ATTRIBUTE_DIRECTORY) != 0);
    return ok ? 2 : 1;
}

int BotLuaHash32(lua_State* L)
{
    const char* s = luaL_checkstring(L, 1);
    std::uint32_t h = 0x55555555u;
    for (const char* p = s; *p; ++p) h = ((h << 5) | (h >> 27)) + static_cast<std::uint8_t>(*p);
    lua_pushinteger(L, static_cast<lua_Integer>(static_cast<std::int32_t>(h)));
    return 1;
}

int BotLuaHash64(lua_State* L)
{
    const char* s = luaL_checkstring(L, 1);
    std::uint64_t h = 1469598103934665603ULL;
    for (const char* p = s; *p; ++p) {
        h ^= (std::uint8_t)*p;
        h *= 1099511628211ULL;
    }
    lua_pushinteger(L, (lua_Integer)h);
    return 1;
}

int BotLuaGetMac(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    std::string v;
    if (rt) { std::lock_guard<std::mutex> lk(rt->mu); v = rt->macAddr; }
    if (v.empty()) lua_pushnil(L);
    else lua_pushstring(L, v.c_str());
    return 1;
}

int BotLuaSetMac(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    const char* s = luaL_checkstring(L, 1);
    if (rt) { std::lock_guard<std::mutex> lk(rt->mu); rt->macAddr = s ? s : ""; }
    return 0;
}

int BotLuaRandomMac(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    std::string v = RandomMac();
    if (rt) { std::lock_guard<std::mutex> lk(rt->mu); rt->macAddr = v; }
    lua_pushstring(L, v.c_str());
    return 1;
}

int BotLuaGetGid(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    std::string v;
    if (rt) {
        std::lock_guard<std::mutex> lk(rt->mu);
        v = rt->gidVal.empty() ? rt->ridVal : rt->gidVal;
    }
    if (v.empty()) lua_pushnil(L);
    else lua_pushstring(L, v.c_str());
    return 1;
}

int BotLuaSetGid(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    const char* s = luaL_checkstring(L, 1);
    if (rt) { std::lock_guard<std::mutex> lk(rt->mu); rt->gidVal = s ? s : ""; }
    return 0;
}

int BotLuaRandomGid(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    std::string v = RandomHex(32);
    if (rt) {
        std::lock_guard<std::mutex> lk(rt->mu);
        rt->gidVal = v;
        rt->ridVal = v;
    }
    lua_pushstring(L, v.c_str());
    return 1;
}

int BotLuaGetRid(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    std::string v;
    if (rt) { std::lock_guard<std::mutex> lk(rt->mu); v = rt->ridVal; }
    if (v.empty()) lua_pushnil(L);
    else lua_pushstring(L, v.c_str());
    return 1;
}

int BotLuaSetRid(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    const char* s = luaL_checkstring(L, 1);
    if (rt) {
        std::lock_guard<std::mutex> lk(rt->mu);
        rt->ridVal = s ? s : "";
        rt->gidVal = s ? s : "";
    }
    return 0;
}

int BotLuaRandomRid(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    std::string v = RandomHex(32);
    if (rt) {
        std::lock_guard<std::mutex> lk(rt->mu);
        rt->ridVal = v;
        rt->gidVal = v;
    }
    lua_pushstring(L, v.c_str());
    return 1;
}

std::string BotLuaJsonEscape(const char* s)
{
    std::string out;
    if (!s) return out;
    for (const char* p = s; *p; ++p) {
        if (*p == '"' || *p == '\\') { out.push_back('\\'); out.push_back(*p); }
        else if (*p == '\n') out += "\\n";
        else if (*p == '\r') out += "\\r";
        else if (*p == '\t') out += "\\t";
        else out.push_back(*p);
    }
    return out;
}

int BotLuaMakeRequest(lua_State* L)
{
    const char* url = luaL_checkstring(L, 1);
    const char* method = luaL_optstring(L, 2, "GET");
    const char* body = luaL_optstring(L, 3, nullptr);
    int status = 0;
    std::string resp;
    DiHttpRequest(url, method, body, &status, &resp);
    if (status <= 0) return 0;
    lua_createtable(L, 0, 2);
    lua_pushinteger(L, status); lua_setfield(L, -2, "status");
    lua_pushlstring(L, resp.c_str(), resp.size()); lua_setfield(L, -2, "body");
    return 1;
}

int BotLuaSendWebhook(lua_State* L, bool raw)
{
    const char* url = luaL_checkstring(L, 1);
    const char* content = luaL_checkstring(L, 2);
    std::string json;
    if (raw) json = content ? content : "";
    else json = "{\"content\": \"" + BotLuaJsonEscape(content) + "\"}";
    int status = 0;
    std::string resp;
    DiHttpRequest(url, "POST", json.c_str(), &status, &resp);
    lua_pushboolean(L, status >= 200 && status < 300);
    return 1;
}

int BotLuaSendWebhookJson(lua_State* L) { return BotLuaSendWebhook(L, false); }
int BotLuaSendWebhookRaw(lua_State* L) { return BotLuaSendWebhook(L, true); }

int BotLuaSetProxy(lua_State* L)
{
    const char* p = luaL_optstring(L, 1, nullptr);
    SetDiHttpProxy(p);
    return 0;
}

int BotLuaGetProxy(lua_State* L)
{
    std::string p = GetDiHttpProxy();
    if (p.empty()) lua_pushnil(L);
    else lua_pushstring(L, p.c_str());
    return 1;
}

int BotLuaOnPacket(lua_State* L)
{
    luaL_checktype(L, 1, LUA_TFUNCTION);
    lua_pushvalue(L, 1);
    lua_setfield(L, LUA_REGISTRYINDEX, "DeepInternalOnPacket");
    return 0;
}

void RegisterBotLua(lua_State* L);

struct BotLuaScriptThread {
    std::thread th;
    std::atomic<bool> stop{ false };
    std::atomic<bool> done{ false };
    std::string source;
    std::vector<uint8_t> bytecode;
    bool binary = false;
    BotRuntime* rt = nullptr;
};

std::mutex g_botThreadsMtx;
std::unordered_map<BotRuntime*, std::vector<std::unique_ptr<BotLuaScriptThread>>> g_botThreads;

int BotLuaDumpWriter(lua_State*, const void* p, size_t sz, void* ud)
{
    auto* out = (std::vector<uint8_t>*)ud;
    const uint8_t* b = (const uint8_t*)p;
    out->insert(out->end(), b, b + sz);
    return 0;
}

void BotLuaThreadMain(BotLuaScriptThread* st)
{
    t_botExtraStop = &st->stop;
    lua_State* T = luaL_newstate();
    if (T) {
        luaL_openlibs(T);
        BotLuaSetRuntime(T, st->rt, false);
        RegisterBotLua(T);
        lua_sethook(T, BotLuaHook, LUA_MASKCOUNT, 100000);
        int rc = LUA_OK;
        if (st->binary) rc = luaL_loadbufferx(T, (const char*)st->bytecode.data(), st->bytecode.size(), "=thread", "b");
        else rc = luaL_loadstring(T, st->source.c_str());
        if (rc == LUA_OK) rc = lua_pcall(T, 0, 0, 0);
        if (rc != LUA_OK) {
            const char* err = lua_tostring(T, -1);
            if (st->rt && !st->rt->luaStopRequested.load() && !st->stop.load()) {
                st->rt->Log(std::string("Lua thread error: ") + (err ? err : "unknown"));
            }
            lua_pop(T, 1);
        }
        lua_close(T);
    }
    t_botExtraStop = nullptr;
    st->done.store(true);
}

int BotLuaRunThread(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) { lua_pushnil(L); return 1; }
    std::lock_guard<std::mutex> lock(g_botThreadsMtx);
    auto st = std::make_unique<BotLuaScriptThread>();
    st->rt = rt;
    if (lua_isfunction(L, 1)) {
        lua_pushvalue(L, 1);
        int rc = lua_dump(L, BotLuaDumpWriter, &st->bytecode, 0);
        lua_pop(L, 1);
        if (rc != 0 || st->bytecode.empty()) { lua_pushnil(L); return 1; }
        st->binary = true;
    } else {
        st->source = luaL_checkstring(L, 1);
    }
    auto& list = g_botThreads[rt];
    st->th = std::thread(BotLuaThreadMain, st.get());
    list.push_back(std::move(st));
    lua_pushinteger(L, (lua_Integer)list.size());
    return 1;
}

void BotLuaJoinThread(std::unique_ptr<BotLuaScriptThread>& st)
{
    if (!st || !st->th.joinable()) return;
    if (st->th.get_id() == std::this_thread::get_id()) {
        st->th.detach();
        st.release();
        return;
    }
    st->th.join();
}

int BotLuaKillThread(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    if (!rt) return 0;
    int id = static_cast<int>(luaL_checkinteger(L, 1));
    std::unique_ptr<BotLuaScriptThread> victim;
    {
        std::lock_guard<std::mutex> lock(g_botThreadsMtx);
        auto it = g_botThreads.find(rt);
        if (it == g_botThreads.end()) return 0;
        auto& list = it->second;
        if (id < 1 || id > (int)list.size()) return 0;
        victim = std::move(list[(size_t)id - 1]);
        list.erase(list.begin() + (id - 1));
    }
    if (victim) {
        victim->stop.store(true);
        BotLuaJoinThread(victim);
    }
    return 0;
}

void BotLuaStopAllThreads(BotRuntime* rt)
{
    if (!rt) return;
    std::vector<std::unique_ptr<BotLuaScriptThread>> taken;
    {
        std::lock_guard<std::mutex> lock(g_botThreadsMtx);
        auto it = g_botThreads.find(rt);
        if (it != g_botThreads.end()) {
            taken.swap(it->second);
            g_botThreads.erase(it);
        }
    }
    for (auto& st : taken) {
        st->stop.store(true);
        BotLuaJoinThread(st);
    }
}

int BotLuaKillAllThreads(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    BotLuaStopAllThreads(rt);
    return 0;
}

int BotLuaGetThreadsID(lua_State* L)
{
    BotRuntime* rt = BotLuaRuntime(L);
    int n = 0;
    if (rt) {
        std::lock_guard<std::mutex> lock(g_botThreadsMtx);
        auto it = g_botThreads.find(rt);
        if (it != g_botThreads.end()) n = (int)it->second.size();
    }
    lua_pushinteger(L, n);
    return 1;
}

bool BotLuaRuntimeHasThreads(BotRuntime* rt)
{
    if (!rt) return false;
    std::lock_guard<std::mutex> lock(g_botThreadsMtx);
    auto it = g_botThreads.find(rt);
    if (it == g_botThreads.end() || it->second.empty()) return false;
    for (const auto& st : it->second) {
        if (st && !st->done.load()) return true;
    }
    return false;
}

bool BotLuaHasPersistent(lua_State* L, BotRuntime* rt)
{
    if (BotLuaHasCallbacks(L)) return true;
    return BotLuaRuntimeHasThreads(rt);
}

std::string BotLuaLowerCase(std::string s)
{
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string BotLuaFieldString(lua_State* L, int obj, const char* key)
{
    lua_getfield(L, obj, key);
    if (lua_isnil(L, -1)) { lua_pop(L, 1); return ""; }
    size_t len = 0;
    const char* s = luaL_tolstring(L, -1, &len);
    std::string out = s ? std::string(s, len) : "";
    lua_pop(L, 2);
    return out;
}

std::string BotLuaOptString(lua_State* L, int arg)
{
    if (lua_isnoneornil(L, arg)) return "";
    size_t len = 0;
    const char* s = luaL_tolstring(L, arg, &len);
    std::string out = s ? std::string(s, len) : "";
    lua_pop(L, 1);
    return out;
}

bool BotLuaReadBoolField(lua_State* L, int obj, const char* key, bool& out)
{
    lua_getfield(L, obj, key);
    if (lua_isnil(L, -1)) { lua_pop(L, 1); return false; }
    out = lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);
    return true;
}

std::string BotLuaPlatformString(lua_State* L, int arg)
{
    std::string v = BotLuaOptString(L, arg);
    std::string low = BotLuaLowerCase(v);
    if (low == "windows") return "0";
    if (low == "android") return "2";
    if (low == "macos") return "3";
    if (low == "ios") return "4";
    if (low == "ubiconnect") return "5";
    if (low == "steam") return "6";
    if (low == "apple") return "7";
    return v;
}

std::string BotLuaMakeRecord(const std::string& localId, std::string mac, std::string rid,
                             std::string wk, std::string hash, std::string ltoken,
                             std::string platform)
{
    if (mac.empty()) mac = kDefaultMac;
    if (rid.empty()) rid = kDefaultRid;
    if (wk.empty()) wk = kDefaultWk;
    if (hash.empty()) hash = kDefaultHash;
    if (platform.empty()) platform = "0";
    return BotLuaSanitizeField(localId.c_str()) + "|" + BotLuaSanitizeField(mac.c_str()) + "|" +
           BotLuaSanitizeField(rid.c_str()) + "|" + BotLuaSanitizeField(wk.c_str()) + "|" +
           BotLuaSanitizeField(hash.c_str()) + "|" + BotLuaSanitizeField(ltoken.c_str()) + "|" +
           BotLuaSanitizeField(platform.c_str());
}

void BotLuaUpdateDevice(size_t index, int field, const std::string& value)
{
    if (value.empty()) return;
    auto& mgr = MultiBotManager::Get();
    std::lock_guard<std::recursive_mutex> lock(mgr.BotsMutex());
    auto& bots = mgr.GetBots();
    if (index >= bots.size()) return;
    auto& bot = bots[index];
    if (bot.runtime) {
        std::lock_guard<std::mutex> lk(bot.runtime->mu);
        if (field == 0) bot.runtime->macAddr = value;
        else if (field == 1) { bot.runtime->ridVal = value; bot.runtime->gidVal = value; }
        else if (field == 2) bot.runtime->platformId = value;
    }
    if (bot.token.empty()) return;
    std::string err;
    auto parsed = ParseTokenInput(bot.token, err);
    if (!parsed || !parsed->directLtoken) return;
    std::string mac = parsed->mac, rid = parsed->rid, wk = parsed->wk;
    std::string hash = parsed->hash, platform = parsed->platformId;
    if (field == 0) mac = value;
    else if (field == 1) rid = value;
    else if (field == 2) platform = value;
    bot.token = BotLuaMakeRecord(parsed->localId, mac, rid, wk, hash, parsed->token, platform);
}

void BotLuaPushBotObject(lua_State* L, size_t index);

int BotLuaBotGetConsole(lua_State* L)
{
    lua_getfield(L, lua_upvalueindex(2), "console");
    return 1;
}

int BotLuaBotSetMac(lua_State* L)
{
    size_t index = (size_t)lua_tointeger(L, lua_upvalueindex(1));
    BotLuaUpdateDevice(index, 0, BotLuaOptString(L, 2));
    return 0;
}

int BotLuaBotSetRid(lua_State* L)
{
    size_t index = (size_t)lua_tointeger(L, lua_upvalueindex(1));
    BotLuaUpdateDevice(index, 1, BotLuaOptString(L, 2));
    return 0;
}

int BotLuaBotSetPlatform(lua_State* L)
{
    size_t index = (size_t)lua_tointeger(L, lua_upvalueindex(1));
    BotLuaUpdateDevice(index, 2, BotLuaPlatformString(L, 2));
    return 0;
}

int BotLuaBotConnect(lua_State* L)
{
    size_t index = (size_t)lua_tointeger(L, lua_upvalueindex(1));
    auto& mgr = MultiBotManager::Get();
    bool autoReconnect = true, bypass = false;
    bool hasAuto = BotLuaReadBoolField(L, lua_upvalueindex(2), "auto_reconnect", autoReconnect);
    bool hasBypass = BotLuaReadBoolField(L, lua_upvalueindex(2), "bypass_logon", bypass);
    std::lock_guard<std::recursive_mutex> lock(mgr.BotsMutex());
    auto& bots = mgr.GetBots();
    if (index >= bots.size()) return 0;
    auto& bot = bots[index];
    if (hasAuto) bot.automation.autoReconnect = autoReconnect;
    if (bot.runtime) {
        std::lock_guard<std::mutex> lk(bot.runtime->mu);
        if (hasAuto) bot.runtime->automation.autoReconnect = autoReconnect;
        if (hasBypass) bot.runtime->bypassLogon = bypass;
    }
    mgr.StartBot(index);
    return 0;
}

int BotLuaBotDisconnect(lua_State* L)
{
    size_t index = (size_t)lua_tointeger(L, lua_upvalueindex(1));
    MultiBotManager::Get().StopBot(index);
    return 0;
}

int BotLuaBotHasToken(lua_State* L)
{
    size_t index = (size_t)lua_tointeger(L, lua_upvalueindex(1));
    auto& mgr = MultiBotManager::Get();
    std::lock_guard<std::recursive_mutex> lock(mgr.BotsMutex());
    auto& bots = mgr.GetBots();
    bool ok = index < bots.size() && !bots[index].token.empty();
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

void BotLuaPushBotObject(lua_State* L, size_t index)
{
    lua_createtable(L, 0, 16);
    int tbl = lua_gettop(L);
    lua_pushinteger(L, (lua_Integer)index);
    lua_setfield(L, tbl, "__idx");
    lua_newtable(L);
    lua_setfield(L, tbl, "console");
    auto addFn = [&](const char* name, lua_CFunction fn, bool withSelf) {
        lua_pushinteger(L, (lua_Integer)index);
        if (withSelf) lua_pushvalue(L, tbl);
        lua_pushcclosure(L, fn, withSelf ? 2 : 1);
        lua_setfield(L, tbl, name);
    };
    addFn("connect", BotLuaBotConnect, true);
    addFn("disconnect", BotLuaBotDisconnect, false);
    addFn("setMac", BotLuaBotSetMac, false);
    addFn("setRid", BotLuaBotSetRid, false);
    addFn("setPlatform", BotLuaBotSetPlatform, false);
    addFn("getConsole", BotLuaBotGetConsole, true);
    addFn("hasToken", BotLuaBotHasToken, false);
}

void BotLuaApplyAddedDevices(size_t index, const std::string& mac, const std::string& rid,
                             const std::string& platform, const std::string& proxy,
                             const std::string& otp)
{
    auto& mgr = MultiBotManager::Get();
    if (!mac.empty()) BotLuaUpdateDevice(index, 0, mac);
    if (!rid.empty()) BotLuaUpdateDevice(index, 1, rid);
    if (!platform.empty()) BotLuaUpdateDevice(index, 2, platform);
    if (!proxy.empty() || !otp.empty()) mgr.SetBotExtras(index, proxy, otp);
}

int BotLuaAddBot(lua_State* L)
{
    auto& mgr = MultiBotManager::Get();
    int argc = lua_gettop(L);
    if (argc < 1 || lua_isnoneornil(L, 1)) { lua_pushnil(L); return 1; }

    if (lua_istable(L, 1)) {
        int opts = 1;
        std::string name = BotLuaFieldString(L, opts, "name");
        std::string display = BotLuaFieldString(L, opts, "display");
        std::string password = BotLuaFieldString(L, opts, "password");
        std::string mail = BotLuaFieldString(L, opts, "mail");
        if (mail.empty()) mail = BotLuaFieldString(L, opts, "email");
        std::string secret = BotLuaFieldString(L, opts, "secret");
        std::string tokenKey = BotLuaFieldString(L, opts, "token");
        if (tokenKey.empty()) tokenKey = BotLuaFieldString(L, opts, "ltoken");
        std::string mac = BotLuaFieldString(L, opts, "mac");
        std::string rid = BotLuaFieldString(L, opts, "rid");
        std::string wk = BotLuaFieldString(L, opts, "wk");
        std::string hash = BotLuaFieldString(L, opts, "hash");
        std::string platform;
        lua_getfield(L, opts, "platform");
        if (!lua_isnil(L, -1)) platform = BotLuaPlatformString(L, lua_gettop(L));
        lua_pop(L, 1);
        std::string proxy = BotLuaFieldString(L, opts, "proxy");
        std::string otp = BotLuaFieldString(L, opts, "otp");
        if (otp.empty()) otp = BotLuaFieldString(L, opts, "otp_secret");
        if (otp.empty()) otp = BotLuaFieldString(L, opts, "otpsecret");
        bool connect = false;
        BotLuaReadBoolField(L, opts, "connect", connect);
        bool tokenAccount = !tokenKey.empty() || password.empty();
        size_t idx;
        if (tokenAccount) {
            std::string ltoken = tokenKey.empty() ? name : tokenKey;
            if (ltoken.empty()) ltoken = BotLuaFieldString(L, opts, "secret");
            std::string localId = display;
            if (localId.empty()) localId = mail;
            if (localId.empty()) localId = secret;
            if (localId.empty() && name != ltoken) localId = name;
            if (localId.empty()) localId = "Bot";
            std::string record = BotLuaMakeRecord(localId, mac, rid, wk, hash, ltoken, platform);
            idx = mgr.AddBot(localId, record);
            BotLuaApplyAddedDevices(idx, "", "", "", proxy, otp);
        } else {
            std::string user = name.empty() ? mail : name;
            if (user.empty()) user = secret;
            std::string label = display.empty() ? user : display;
            idx = mgr.AddGrowIdBot(label, user, password);
            BotLuaApplyAddedDevices(idx, mac, rid, platform, proxy, otp);
        }
        if (connect) mgr.StartBot(idx);
        BotLuaPushBotObject(L, idx);
        return 1;
    }

    std::string a1 = BotLuaOptString(L, 1);
    std::string a2 = BotLuaOptString(L, 2);
    std::string a3 = BotLuaOptString(L, 3);
    std::string a4 = BotLuaOptString(L, 4);
    std::string a5 = BotLuaOptString(L, 5);
    size_t idx;
    if (argc == 3 && !a2.empty() && a2.find(':') != std::string::npos) {
        idx = mgr.AddGrowIdBot(a1, a1, "");
        BotLuaApplyAddedDevices(idx, a2, a3, "", "", "");
    } else if (argc >= 2 && !a2.empty()) {
        idx = mgr.AddGrowIdBot(a1, a1, a2);
        std::string platform;
        if (!a5.empty()) platform = BotLuaPlatformString(L, 5);
        BotLuaApplyAddedDevices(idx, a3, a4, platform, "", "");
    } else {
        idx = mgr.AddGrowIdBot(a1, a1, "");
        std::string platform;
        if (argc >= 5) platform = BotLuaPlatformString(L, 5);
        BotLuaApplyAddedDevices(idx, a3, a4, platform, "", "");
    }
    BotLuaPushBotObject(L, idx);
    return 1;
}

int BotLuaAddTokenBot(lua_State* L)
{
    std::string token = BotLuaOptString(L, 1);
    if (token.empty()) { lua_pushnil(L); return 1; }
    std::string proxy = BotLuaOptString(L, 2);
    auto& mgr = MultiBotManager::Get();
    size_t n = 0;
    {
        std::lock_guard<std::recursive_mutex> lock(mgr.BotsMutex());
        n = mgr.GetBots().size();
    }
    std::string record = BotLuaMakeRecord("Bot_" + std::to_string(n + 1), "", "", "", "", token, "0");
    size_t idx = mgr.AddBot("", record);
    if (!proxy.empty()) mgr.SetBotExtras(idx, proxy, "");
    BotLuaPushBotObject(L, idx);
    return 1;
}

int BotLuaAddUbiBot(lua_State* L)
{
    std::string email = BotLuaOptString(L, 1);
    std::string password = BotLuaOptString(L, 2);
    std::string otp = BotLuaOptString(L, 3);
    if (email.empty()) { lua_pushnil(L); return 1; }
    auto& mgr = MultiBotManager::Get();
    size_t idx = mgr.AddGrowIdBot(email, email, password);
    if (!otp.empty()) mgr.SetBotExtras(idx, "", otp);
    BotLuaPushBotObject(L, idx);
    return 1;
}

int BotLuaGetBot(lua_State* L)
{
    auto& mgr = MultiBotManager::Get();
    std::lock_guard<std::recursive_mutex> lock(mgr.BotsMutex());
    auto& bots = mgr.GetBots();
    if (lua_gettop(L) == 0 || lua_isnil(L, 1)) {
        BotRuntime* rt = BotLuaRuntime(L);
        if (!rt) { lua_pushnil(L); return 1; }
        for (size_t i = 0; i < bots.size(); ++i) {
            if (bots[i].runtime.get() == rt) {
                BotLuaPushBotObject(L, i);
                return 1;
            }
        }
        lua_pushnil(L);
        return 1;
    }
    if (lua_isnumber(L, 1)) {
        size_t i = (size_t)lua_tointeger(L, 1);
        if (i >= 1 && i <= bots.size()) {
            BotLuaPushBotObject(L, i - 1);
            return 1;
        }
        lua_pushnil(L);
        return 1;
    }
    std::string name = BotLuaLowerCase(BotLuaOptString(L, 1));
    for (size_t i = 0; i < bots.size(); ++i) {
        if (BotLuaLowerCase(bots[i].name) == name) {
            BotLuaPushBotObject(L, i);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int BotLuaGetBots(lua_State* L)
{
    auto& mgr = MultiBotManager::Get();
    std::lock_guard<std::recursive_mutex> lock(mgr.BotsMutex());
    auto& bots = mgr.GetBots();
    lua_createtable(L, (int)bots.size(), 0);
    for (size_t i = 0; i < bots.size(); ++i) {
        BotLuaPushBotObject(L, i);
        lua_rawseti(L, -2, (lua_Integer)i + 1);
    }
    return 1;
}

int BotLuaGetBotCount(lua_State* L)
{
    auto& mgr = MultiBotManager::Get();
    std::lock_guard<std::recursive_mutex> lock(mgr.BotsMutex());
    lua_pushinteger(L, static_cast<lua_Integer>(mgr.GetBots().size()));
    return 1;
}

void RegisterBotLua(lua_State* L)
{
    lua_newtable(L);
    auto reg = [&](lua_CFunction fn, const char* name) {
        lua_pushcfunction(L, fn);
        lua_setfield(L, -2, name);
        lua_pushcfunction(L, fn);
        lua_setglobal(L, name);
    };
    reg(BotLuaLog, "print");
    reg(BotLuaLog, "printT");
    reg(BotLuaLog, "PrintT");
    reg(BotLuaLog, "log");
    reg(BotLuaLog, "Log");
    reg(BotLuaLog, "doLog");
    reg(BotLuaLog, "logToConsole");
    reg(BotLuaLog, "botLog");
    reg(BotLuaToast, "toast");
    reg(BotLuaToast, "doToast");
    reg(BotLuaSendVariant, "sendVariant");
    reg(BotLuaSendVariant, "sendVarlist");
    reg(BotLuaSendVariant, "SendVarlist");
    reg(BotLuaSendPacket, "sendText");
    reg(BotLuaSendPacket, "sendPacket");
    reg(BotLuaSendPacket, "SendPacket");
    reg(BotLuaSendPacketRaw, "sendPacketRaw");
    reg(BotLuaSendPacketRaw, "SendPacketRaw");
    reg(BotLuaSendPacketRaw, "SendPacketRawClient");
    reg(BotLuaGetPos, "getPos");
    reg(BotLuaGetPos, "GetPos");
    reg(BotLuaGetLocal, "getLocal");
    reg(BotLuaGetLocal, "GetLocal");
    reg(BotLuaGetWorld, "getWorld");
    reg(BotLuaGetWorld, "GetWorld");
    reg(BotLuaGetScreenSize, "getScreenSize");
    reg(BotLuaGetScreenSize, "GetScreenSize");
    reg(BotLuaGetCamera, "getCamera");
    reg(BotLuaGetCamera, "GetCamera");
    reg(BotLuaSetCamera, "setCamera");
    reg(BotLuaSetCamera, "SetCamera");
    reg(BotLuaWorldToScreen, "worldToScreen");
    reg(BotLuaWorldToScreen, "WorldToScreen");
    reg(BotLuaGetTile, "getTile");
    reg(BotLuaGetTile, "GetTile");
    reg(BotLuaGetTiles, "getTiles");
    reg(BotLuaGetTiles, "GetTiles");
    reg(BotLuaGetExtraTile, "getExtraTile");
    reg(BotLuaCheckTile, "checkTile");
    reg(BotLuaCheckTile, "CheckTile");
    reg(BotLuaSetTile, "setTile");
    reg(BotLuaSetTile, "SetTile");
    reg(BotLuaTileLabel, "tileLabel");
    reg(BotLuaScanWorld, "scanWorld");
    reg(BotLuaFindItem, "findItem");
    reg(BotLuaArrowToItem, "arrowToItem");
    reg(BotLuaExportWorld, "exportWorld");
    reg(BotLuaGetTouchAtWorldPos, "getTouchAtWorldPos");
    reg(BotLuaGetTouchAtScreenPos, "getTouchAtScreenPos");
    reg(BotLuaGetInventory, "getInventory");
    reg(BotLuaGetInventory, "GetInventory");
    reg(BotLuaGetItemCount, "getItemCount");
    reg(BotLuaGetItemCount, "GetItemCount");
    reg(BotLuaGetItemByID, "getItemByID");
    reg(BotLuaGetItemByName, "getItemByName");
    reg(BotLuaItemName, "itemName");
    reg(BotLuaItemId, "itemId");
    reg(BotLuaItemSearch, "itemSearch");
    reg(BotLuaGetItemInfo, "getItemInfo");
    reg(BotLuaGetItemInfo, "GetIteminfo");
    reg(BotLuaGetItemInfo, "GetItemInfo");
    reg(BotLuaGetItemInfo, "getIteminfo");
    reg(BotLuaIsSolid, "isSolid");
    reg(BotLuaIsSolid, "IsSolid");
    reg(BotLuaRequestCollect, "requestCollect");
    reg(BotLuaRequestCollect, "RequestCollect");
    reg(BotLuaTileChange, "requestTileChange");
    reg(BotLuaTileChange, "RequestTileChange");
    reg(BotLuaTileChange, "TileChangeRequest");
    reg(BotLuaGetPlayerlist, "getPlayerlist");
    reg(BotLuaGetPlayers, "getPlayers");
    reg(BotLuaGetPlayers, "GetPlayers");
    reg(BotLuaGetPlayerByNetID, "getPlayerByNetID");
    reg(BotLuaGetPlayerNameByNetId, "getPlayerNameByNetId");
    reg(BotLuaGetObjects, "getObjects");
    reg(BotLuaGetObjects, "GetObjects");
    reg(BotLuaGetWorldObject, "getWorldObject");
    reg(BotLuaGetNpc, "getNpc");
    reg(BotLuaEmptyTable, "getAccesslist");
    reg(BotLuaEmptyTable, "GetAccesslist");
    reg(BotLuaEmptyTable, "getGhost");
    reg(BotLuaEmptyTable, "GetGhost");
    reg(BotLuaGetPing, "getPing");
    reg(BotLuaGetPing, "GetPing");
    reg(BotLuaEntranceCheck, "entranceCheck");
    reg(BotLuaDropItem, "dropItem");
    reg(BotLuaTrashItem, "trashItem");
    reg(BotLuaRespawn, "respawn");
    reg(BotLuaSay, "say");
    reg(BotLuaAcceptAccess, "acceptAccess");
    reg(BotLuaWarp, "warpTo");
    reg(BotLuaWarp, "WarpTo");
    reg(BotLuaWarp, "botWarp");
    reg(BotLuaToggleCheat, "toggleCheat");
    reg(BotLuaToggleCheat, "ToggleCheat");
    reg(BotLuaGetCheat, "getCheat");
    reg(BotLuaGetCheat, "GetCheat");
    reg(BotLuaCantTakeGems, "cantTakeGems");
    reg(BotLuaCantTakeItem, "cantTakeItem");
    reg(BotLuaEditToggle, "EditToggle");
    reg(BotLuaSleep, "sleep");
    reg(BotLuaSleep, "Sleep");
    reg(BotLuaHash32, "hash32");
    reg(BotLuaHash32, "Hash32");
    reg(BotLuaHash64, "hash64");
    reg(BotLuaHash64, "Hash64");
    reg(BotLuaGetCurrentTimeInternal, "getCurrentTimeInternal");
    reg(BotLuaGetCachePath, "getCachePath");
    reg(BotLuaCheckPath, "checkPath");
    reg(BotLuaOnPacket, "onPacket");
    reg(BotLuaOnPacket, "ChangeHook");
    reg(BotLuaAddCallback, "AddCallback");
    reg(BotLuaAddCallback, "addCallback");
    reg(BotLuaAddHook, "AddHook");
    reg(BotLuaAddHook, "addHook");
    reg(BotLuaRemoveCallback, "RemoveCallback");
    reg(BotLuaRemoveCallback, "removeCallback");
    reg(BotLuaRemoveCallback, "RemoveHook");
    reg(BotLuaRemoveCallback, "removeHook");
    reg(BotLuaRemoveCallbacks, "RemoveCallbacks");
    reg(BotLuaRemoveCallbacks, "removeCallbacks");
    reg(BotLuaRunThread, "runThread");
    reg(BotLuaRunThread, "RunThread");
    reg(BotLuaKillThread, "killThread");
    reg(BotLuaKillAllThreads, "killAllThread");
    reg(BotLuaKillAllThreads, "killAllThreads");
    reg(BotLuaGetThreadsID, "getThreadsID");
    reg(BotLuaMakeRequest, "makeRequest");
    reg(BotLuaSendWebhookJson, "sendWebhook");
    reg(BotLuaSendWebhookRaw, "SendWebhook");
    reg(BotLuaSetProxy, "setProxy");
    reg(BotLuaGetProxy, "getProxy");
    reg(BotLuaGetMac, "getMac");
    reg(BotLuaSetMac, "setMac");
    reg(BotLuaRandomMac, "randomMac");
    reg(BotLuaGetGid, "getGid");
    reg(BotLuaSetGid, "setGid");
    reg(BotLuaRandomGid, "randomGid");
    reg(BotLuaGetRid, "getRid");
    reg(BotLuaSetRid, "setRid");
    reg(BotLuaRandomRid, "randomRid");
    reg(BotLuaUnmappedStub, "getDiscordID");
    reg(BotLuaUnmappedStub, "getSignal");
    reg(BotLuaMessageBox, "MessageBox");
    reg(BotLuaMessageBox, "messageBox");
    reg(BotLuaPathFind, "PathFind");
    reg(BotLuaPathFind, "pathFind");
    reg(BotLuaPathFind, "FindPath");
    reg(BotLuaPathFind, "findPath");
    reg(BotLuaCheckPathFind, "CheckPath");
    reg(BotLuaAddBot, "addBot");
    reg(BotLuaAddBot, "AddBot");
    reg(BotLuaAddTokenBot, "addTokenBot");
    reg(BotLuaAddTokenBot, "AddTokenBot");
    reg(BotLuaAddUbiBot, "addUbiBot");
    reg(BotLuaAddUbiBot, "AddUbiBot");
    reg(BotLuaGetBot, "getBot");
    reg(BotLuaGetBots, "getBots");
    reg(BotLuaGetBotCount, "getBotCount");
    reg(BotLuaGetInfo, "getBotInfo");
    reg(BotLuaGetInfo, "GetBotInfo");
    reg(BotLuaGetInfo, "getInfo");
    lua_setglobal(L, "gt");

    lua_newtable(L);
    lua_pushinteger(L, 0); lua_setfield(L, -2, "windows");
    lua_pushinteger(L, 2); lua_setfield(L, -2, "android");
    lua_pushinteger(L, 3); lua_setfield(L, -2, "macos");
    lua_pushinteger(L, 4); lua_setfield(L, -2, "ios");
    lua_pushinteger(L, 5); lua_setfield(L, -2, "ubiconnect");
    lua_pushinteger(L, 6); lua_setfield(L, -2, "steam");
    lua_pushinteger(L, 7); lua_setfield(L, -2, "apple");
    lua_setglobal(L, "Platform");

    lua_newtable(L);
    lua_pushcfunction(L, BotLuaTimerCreate); lua_setfield(L, -2, "Create");
    lua_pushcfunction(L, BotLuaTimerDestroy); lua_setfield(L, -2, "Destroy");
    lua_pushcfunction(L, BotLuaTimerExists); lua_setfield(L, -2, "Exists");
    lua_pushcfunction(L, BotLuaTimerUpdate); lua_setfield(L, -2, "Update");
    lua_pushcfunction(L, BotLuaTimerDestroy); lua_setfield(L, -2, "Remove");
    lua_setglobal(L, "timer");

    lua_newtable(L);
    lua_pushcfunction(L, BotLuaLog); lua_setfield(L, -2, "log");
    lua_pushcfunction(L, BotLuaWarp); lua_setfield(L, -2, "warp");
    lua_pushcfunction(L, BotLuaWarp); lua_setfield(L, -2, "warpTo");
    lua_pushcfunction(L, BotLuaSendPacket); lua_setfield(L, -2, "sendPacket");
    lua_pushcfunction(L, BotLuaSendVariant); lua_setfield(L, -2, "sendVariant");
    lua_pushcfunction(L, BotLuaSleep); lua_setfield(L, -2, "sleep");
    lua_pushcfunction(L, BotLuaGetInfo); lua_setfield(L, -2, "getInfo");
    lua_pushcfunction(L, BotLuaGetWorld); lua_setfield(L, -2, "getWorld");
    lua_pushcfunction(L, BotLuaGetLocal); lua_setfield(L, -2, "getLocal");
    lua_setglobal(L, "bot");
}

}  // namespace

void RunBotLuaScript(std::shared_ptr<BotRuntime> runtime, std::string source)
{
    if (!runtime) return;
    runtime->luaStopRequested.store(false);
    {
        std::lock_guard<std::mutex> lk(runtime->mu);
        runtime->luaStatus = "Running";
    }
    {
        std::lock_guard<std::mutex> lk(runtime->luaEventMu);
        runtime->luaEvents.clear();
    }
    lua_State* L = luaL_newstate();
    if (!L) {
        runtime->luaRunning.store(false);
        std::lock_guard<std::mutex> lk(runtime->mu);
        runtime->luaStatus = "Error: lua alloc failed";
        return;
    }
    luaL_openlibs(L);
    BotLuaSetRuntime(L, runtime.get(), true);
    RegisterBotLua(L);
    lua_sethook(L, BotLuaHook, LUA_MASKCOUNT, 100000);
    int rc = luaL_dostring(L, source.c_str());
    bool stopped = runtime->luaStopRequested.load();
    if (rc == LUA_OK) {
        BotLuaInvokeEvent(L, "OnJoinWorld", 0, [](lua_State*) {});
        BotLuaPump(L);
        while (!runtime->luaStopRequested.load() && BotLuaHasPersistent(L, runtime.get())) {
            BotLuaPump(L);
            if (runtime->luaStopRequested.load()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        stopped = runtime->luaStopRequested.load();
        std::lock_guard<std::mutex> lk(runtime->mu);
        runtime->luaStatus = stopped ? "Stopped" : "Finished";
    } else {
        const char* err = lua_tostring(L, -1);
        std::string msg = err ? err : "unknown error";
        {
            std::lock_guard<std::mutex> lk(runtime->mu);
            runtime->luaStatus = stopped ? "Stopped" : ("Error: " + msg);
        }
        if (!stopped) runtime->Log("Lua error: " + msg);
    }
    BotLuaStopAllThreads(runtime.get());
    lua_close(L);
    runtime->luaRunning.store(false);
}

}  // namespace di::multibot
