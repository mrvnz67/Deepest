#include "itemdb.hpp"
#include "compat.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>

namespace di {

namespace {

struct Entry {
    uint32_t Id;
    std::string Name;
    uint8_t Type;
    ItemInfoFull Info;
};

std::vector<Entry> g_items;
std::map<uint32_t, size_t> g_byId;
std::map<std::string, uint32_t> g_byName;
std::atomic<bool> g_ready{false};
std::mutex g_loadMtx;

uint32_t ReadU16(const uint8_t* p) { return p[0] | (p[1] << 8); }
uint32_t ReadU32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

bool Printable(const uint8_t* b, int len) {
    for (int i = 0; i < len; ++i) {
        if (b[i] < 32 || b[i] >= 127) return false;
    }
    return true;
}

void DecodeName(const uint8_t* src, int len, uint32_t id, std::string* out) {
    static const char* key = "PBG892FXX982ABC*";
    out->resize(len);
    for (int i = 0; i < len; ++i) (*out)[i] = (char)(src[i] ^ key[(i + id) % 16]);
}

bool CursorNeed(const uint8_t* d, size_t n, size_t p, size_t sz) { return p + sz <= n; }

bool ParseBuffer(const uint8_t* d, size_t n, int* outCount) {
    if (n < 6) return false;
    int ver = ReadU16(d);
    int count = (int)ReadU32(d + 2);
    if (ver < 11 || ver > 40 || count <= 0 || count > 100000) return false;
    *outCount = count;

    size_t pos = 6;
    while (pos + 12 <= n) {
        uint32_t id = ReadU32(d + pos);
        if (id <= 40000) {
            uint16_t nameLen = (uint16_t)ReadU16(d + pos + 8);
            if (nameLen > 0 && nameLen <= 64 && pos + 10 + nameLen + 2 <= n) {
                const uint8_t* nm = d + pos + 10;
                std::string name;
                DecodeName(nm, nameLen, id, &name);
                bool ok = !name.empty();
                for (char c : name) { if ((c & 0x80) || c < 32) { ok = false; break; } }
                if (ok) {
                    uint16_t texLen = (uint16_t)ReadU16(d + pos + 10 + nameLen);
                    if (texLen > 4 && texLen <= 64 && pos + 12 + nameLen + texLen <= n) {
                        const uint8_t* tex = d + pos + 12 + nameLen;
                        bool texOk = Printable(tex, texLen) && tex[texLen - 1] == 'x'
                            && tex[texLen - 2] == 'e' && tex[texLen - 3] == 't' && tex[texLen - 4] == 't';
                        if (texOk) {
                            ItemInfoFull fi{};
                            fi.Id = id; fi.Name = name;
                            {
                                size_t c = pos;
                                auto R8 = [&](uint8_t& v) { if (!CursorNeed(d, n, c, 1)) return false; v = d[c++]; return true; };
                                auto R16 = [&](uint16_t& v) { if (!CursorNeed(d, n, c, 2)) return false; v = (uint16_t)ReadU16(d + c); c += 2; return true; };
                                auto R32 = [&](uint32_t& v) { if (!CursorNeed(d, n, c, 4)) return false; v = ReadU32(d + c); c += 4; return true; };
                                auto RS = [&]() -> bool {
                                    uint16_t l = 0;
                                    if (!R16(l)) return false;
                                    if (!CursorNeed(d, n, c, l)) return false;
                                    c += l;
                                    return true;
                                };
                                bool okp = true;
                                if (okp) okp = R32(fi.Id);
                                if (okp) okp = R16(fi.Flags);
                                if (okp) okp = R8(fi.Type);
                                if (okp) okp = R8(fi.Material);
                                if (okp) okp = RS();
                                if (okp) okp = RS();
                                if (okp) okp = R32(fi.TextureHash);
                                if (okp) okp = R8(fi.VisualEffect);
                                if (okp) okp = R32(fi.CookingTime);
                                if (okp) okp = R8(fi.CoordX);
                                if (okp) okp = R8(fi.CoordY);
                                if (okp) okp = R8(fi.TextureType);
                                if (okp) okp = R8(fi.Stripey);
                                if (okp) okp = R8(fi.CollisionType);
                                if (okp) okp = R8(fi.Health);
                                if (okp) okp = R32(fi.ResetTime);
                                if (okp) okp = R8(fi.ClothingType);
                                if (okp) okp = R16(fi.Rarity);
                                if (okp) okp = R8(fi.MaxAmount);
                                std::string extra;
                                if (okp) {
                                    if (!CursorNeed(d, n, c, 2)) okp = false;
                                    else { uint16_t l = (uint16_t)ReadU16(d + c); if (CursorNeed(d, n, c + 2, l)) { extra.assign((const char*)d + c + 2, l); } c += 2 + l; }
                                }
                                fi.ExtraFile = extra;
                                if (okp) okp = R32(fi.ExtraFileHash);
                                if (okp) okp = R32(fi.AnimationTime);
                                if (okp) okp = RS(); if (okp) okp = RS(); if (okp) okp = RS(); if (okp) okp = RS();
                                uint8_t sb = 0, so = 0, tb = 0, tl = 0;
                                if (okp) okp = R8(sb); if (okp) okp = R8(so); if (okp) okp = R8(tb); if (okp) okp = R8(tl);
                                fi.SeedBg = sb; fi.SeedFg = so;
                                uint32_t sc = 0, soc = 0;
                                if (okp) okp = R32(sc); if (okp) okp = R32(soc);
                                fi.SeedColor = sc; fi.SeedOverlayColor = soc;
                                if (okp) okp = R32(fi.Ingredient);
                                if (okp) okp = R32(fi.GrowTime);
                                if (okp) okp = R32(fi.FxFlag);
                            }
                            fi.Texture.assign((const char*)tex, texLen);
                            if (g_byId.find(id) == g_byId.end()) {
                                g_byId[id] = g_items.size();
                                g_items.push_back({ id, name, d[pos + 6], fi });
                                std::string lower;
                                lower.reserve(name.size());
                                for (char c : name) lower.push_back((char)tolower((unsigned char)c));
                                if (g_byName.find(lower) == g_byName.end()) g_byName[lower] = id;
                            }
                            pos += 12 + (size_t)nameLen + texLen;
                            continue;
                        }
                    }
                }
            }
        }
        pos += 1;
    }
    return true;
}

}  // namespace

bool ItemDbLoad(const char* path) {
    if (g_ready.load(std::memory_order_acquire)) return true;
    std::lock_guard<std::mutex> lk(g_loadMtx);
    if (g_ready.load(std::memory_order_acquire)) return true;
    if (!path || !*path) return false;
    FILE* fp = std::fopen(path, "rb");
    if (!fp) return false;
    std::fseek(fp, 0, SEEK_END);
    long sz = std::ftell(fp);
    std::fseek(fp, 0, SEEK_SET);
    if (sz < 6 || sz > (1024 * 1024 * 64)) {
        std::fclose(fp);
        return false;
    }
    std::vector<uint8_t> buf((size_t)sz);
    size_t got = std::fread(buf.data(), 1, buf.size(), fp);
    std::fclose(fp);
    if (got != buf.size()) return false;

    int count = 0;
    if (!ParseBuffer(buf.data(), buf.size(), &count)) return false;
    g_ready.store(true, std::memory_order_release);
    DeepestInfoLog("items.dat decode %d itemid (%s)", (int)g_items.size(), path);
    return true;
}

bool ItemDbEnsure(const char* dir) {
    if (g_ready.load(std::memory_order_acquire)) return true;
    if (!dir || !*dir) return false;
    std::string path = std::string(dir) + "/items.dat";
    return ItemDbLoad(path.c_str());
}

bool ItemDbReady() { return g_ready.load(std::memory_order_acquire); }
int ItemDbCount() { return (int)g_items.size(); }

bool ItemDbName(uint32_t id, std::string* out) {
    if (!g_ready) return false;
    auto it = g_byId.find(id);
    if (it == g_byId.end()) return false;
    *out = g_items[it->second].Name;
    return true;
}

bool ItemDbType(uint32_t id, uint8_t* out) {
    if (!g_ready) return false;
    auto it = g_byId.find(id);
    if (it == g_byId.end()) return false;
    *out = g_items[it->second].Type;
    return true;
}

bool ItemDbInfo(uint32_t id, ItemInfoFull* out) {
    if (!g_ready || !out) return false;
    auto it = g_byId.find(id);
    if (it == g_byId.end()) return false;
    *out = g_items[it->second].Info;
    return true;
}

bool ItemDbId(const std::string& name, uint32_t* out) {
    if (!g_ready) return false;
    std::string lower;
    lower.reserve(name.size());
    for (char c : name) lower.push_back((char)tolower((unsigned char)c));
    auto it = g_byName.find(lower);
    if (it == g_byName.end()) return false;
    *out = it->second;
    return true;
}

std::vector<std::pair<uint32_t, std::string>> ItemDbSearch(const std::string& sub, int max) {
    std::vector<std::pair<uint32_t, std::string>> res;
    if (!g_ready) return res;
    std::string lower;
    lower.reserve(sub.size());
    for (char c : sub) lower.push_back((char)tolower((unsigned char)c));
    for (const Entry& e : g_items) {
        if (res.size() >= (size_t)max) break;
        std::string l2;
        l2.reserve(e.Name.size());
        for (char c : e.Name) l2.push_back((char)tolower((unsigned char)c));
        if (l2.find(lower) != std::string::npos) res.push_back({ e.Id, e.Name });
    }
    return res;
}

std::vector<ItemInfoFull> ItemDbSearchFull(const std::string& sub, int max) {
    std::vector<ItemInfoFull> res;
    if (!g_ready || max <= 0) return res;
    std::string q;
    q.reserve(sub.size());
    for (char c : sub) q.push_back((char)tolower((unsigned char)c));
    while (!q.empty() && (q.front() == ' ' || q.front() == '\t')) q.erase(q.begin());
    while (!q.empty() && (q.back() == ' ' || q.back() == '\t')) q.pop_back();
    if (q.empty()) return res;
    bool numeric = true;
    for (char c : q) if (c < '0' || c > '9') numeric = false;
    if (numeric && q.size() <= 9) {
        uint32_t id = (uint32_t)strtoul(q.c_str(), nullptr, 10);
        auto it = g_byId.find(id);
        if (it != g_byId.end()) res.push_back(g_items[it->second].Info);
        return res;
    }
    std::vector<std::pair<int, size_t>> scored;
    for (size_t i = 0; i < g_items.size(); ++i) {
        const Entry& e = g_items[i];
        std::string low;
        low.reserve(e.Name.size());
        for (char c : e.Name) low.push_back((char)tolower((unsigned char)c));
        size_t pos = low.find(q);
        if (pos == std::string::npos) continue;
        int score = (low == q) ? 0 : (pos == 0 ? 1 : 2);
        scored.push_back({ score, i });
    }
    std::sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) {
        if (a.first != b.first) return a.first < b.first;
        return a.second < b.second;
    });
    for (auto& s : scored) {
        if ((int)res.size() >= max) break;
        res.push_back(g_items[s.second].Info);
    }
    return res;
}

const char* ItemDbTypeName(uint8_t t) {
    static const char* names[] = {
        "Fist","Wrench","UserDoor","Lock","Gems","Treasure","Deadly","Trampoline","Consumable","Gateway","Sign","SfxWithExtraFrame","Boombox","Door","Platform","Bedrock","Lava","Normal","Background","Seed","Clothes","NormalWithExtraFrame","BackgdSfxExtraFrame","BackBoombox","Bouncy","Pointy","Portal","Checkpoint","Musicnote","Ice","RaceFlag","Switcheroo","Chest","Mailbox","Bulletin","Pinata","Dice","Component","Provider","Lab","Achievement","WeatherMachine","Scoreboard","Sungate","Profile","DeadlyIfOn","HeartMonitor","DonationBox","Toybox","Mannequin","Camera","Magicegg","Team","GameGen","Xenonite","Dressup","Crystal","Burglar","Compactor","Spotlight","Wind","DisplayBlock","Vending","Fishtank","Petfish","Solar","Forge","GivingTree","GivingTreeStump","Steampunk","SteamLavaIfOn","SteamOrgan","Tamagotchi","Sewing","Flag","LobsterTrap","Artcanvas","BattleCage","PetTrainer","SteamEngine","LockBot","WeatherSpecial","SpiritStorage","DisplayShelf","VipDoor","ChalTimer","ChalFlag","FishMount","Portrait","WeatherSpecial2","Fossil","FossilPrep","DnaMachine","Blaster","Valhowla","Chemsynth","Chemtank","Storage","Oven","SuperMusic","Geigercharge","AdventureReset","TombRobber","Faction","RedFaction","GreenFaction","BlueFaction","Artifact","TrampolineMomentum","FishgotchiTank","FishingBlock","ItemSucker","ItemPlanter","Robot","Command","LuckyTicket","StatsBlock","FieldNode","OuijaBoard","ArchitectMachine","Starship","Autodelete","Boombox2","AutoActionBreak","AutoActionHarvest","AutoActionHarvestSuck","LightningCloud","PhasedBlock","Mud","RootCutting","PasswordStorage","PhasedBlock2","Bomb","PveNpc","InfinityWeatherMachine","Slime","Acid","Completionist","PunchToggle","AnzuBlock","FeedingBlock","KrankensBlock","FriendsEntrance","Pearls"
    };
    if (t < 144) return names[t];
    return "Unknown";
}

const char* ItemDbClothingName(uint8_t c) {
    static const char* n[] = { "None","Shirt","Pants","Shoes","Face","Hand","Back","Hair","Neck" };
    return c < 9 ? n[c] : "Unknown";
}

const char* ItemDbCollisionName(uint8_t c) {
    static const char* n[] = { "None","Full","JumpThrough","Gateway","CollideIfOff","OneWay","VipDoor","JumpDown","Adventure","CollideIfOn","Faction","Guild","Cloud","FriendEntrance" };
    return c < 14 ? n[c] : "Unknown";
}

const char* ItemDbMaterialName(uint8_t m) {
    static const char* n[] = { "Wooden","Glass","Rock","Metal" };
    return m < 4 ? n[m] : "Unknown";
}

const char* ItemDbTextureTypeName(uint8_t t) {
    static const char* n[] = { "SingleFrameAlone","SingleFrame","SmartEdge","SmartEdgeHoriz","SmartCling","SmartCling2","SmartOuter","Random","SmartEdgeVert","SmartEdgeHorizCave","SmartEdgeDiagon" };
    return t < 11 ? n[t] : "Unknown";
}

}  // namespace di

bool IsSolidItemId(int id) {
    if (id <= 0) return false;
    di::ItemInfoFull info{};
    if (!di::ItemDbInfo((uint32_t)id, &info)) return true;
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
