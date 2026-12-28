#include "bot_store.hpp"

#include "compat.hpp"
#include "gt_login.hpp"
#include "mini_json.hpp"
#include "multibot_manager.hpp"

#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace di::multibot {

namespace {

std::string BotJsonPath() {
    std::string dir = di::DiFilesDir();
    if (!dir.empty()) return dir + "/bot.json";
    return "bot.json";
}

}  // namespace

bool StoreSaveBots(std::string* errOut) {
    auto& mgr = MultiBotManager::Get();
    auto& bots = mgr.GetBots();
    std::string json = "{\n  \"bots\": [\n";
    for (std::size_t bi = 0; bi < bots.size(); ++bi) {
        const auto& bot = bots[bi];
        const auto& a = bot.automation;
        std::vector<std::string> kv;
        auto S = [&](const char* k, const std::string& v) { kv.push_back(std::string("\"") + k + "\":\"" + JsonEscapeStr(v) + "\""); };
        auto B = [&](const char* k, bool v) { kv.push_back(std::string("\"") + k + "\":" + (v ? "true" : "false")); };
        auto I = [&](const char* k, int v) { kv.push_back(std::string("\"") + k + "\":" + std::to_string(v)); };
        S("name", bot.name);
        S("loginMode", bot.loginMode);
        S("token", bot.token);
        S("username", bot.username);
        S("password", bot.password);
        S("targetWorld", bot.targetWorld);
        S("luaScript", bot.luaScript);
        B("autoFarm", a.autoFarm); B("autoCollect", a.autoCollect); B("antiTakeGems", a.antiTakeGems);
        B("antiGhost", a.antiGhost);
        B("fastDice", a.fastDice); B("fishing", a.fishing); B("pathFinder", a.pathFinder);
        B("put", a.put); B("breakBlocks", a.breakBlocks); B("collect", a.collect);
        I("itemId", a.itemId); I("punchDelayMs", a.punchDelayMs); I("placeDelayMs", a.placeDelayMs);
        I("collectRadius", a.collectRadius); I("collectDelayMs", a.collectDelayMs);
        {
            std::string box;
            for (int i = 0; i < 25; ++i) { if (i) box += ','; box += a.box[i] ? '1' : '0'; }
            S("box", box);
        }
        B("rotationEnabled", a.rotationEnabled); I("rotationIntervalSec", a.rotationIntervalSec);
        I("rotationMode", a.rotationMode); S("rotationWorld", a.rotationWorld);
        S("rotationStorageWorld", a.rotationStorageWorld);
        S("rotationStorageWorldSeed", a.rotationStorageWorldSeed);
        S("rotationStorageWorldPack", a.rotationStorageWorldPack);
        I("rotationBlockId", a.rotationBlockId); I("rotationSeedId", a.rotationSeedId);
        I("rotationHits", a.rotationHits); I("rotationPlaceDelayMs", a.rotationPlaceDelayMs);
        I("rotationBreakDelayMs", a.rotationBreakDelayMs); I("rotationFloatDelayMs", a.rotationFloatDelayMs);
        I("rotationStaticDelayMs", a.rotationStaticDelayMs); I("rotationPnbDelayMs", a.rotationPnbDelayMs);
        I("rotationPlantDelayMs", a.rotationPlantDelayMs); I("rotationHarvestDelayMs", a.rotationHarvestDelayMs);
        I("rotationPunchDelayMs", a.rotationPunchDelayMs); I("rotationMaxBlock", a.rotationMaxBlock);
        I("rotationWidth", a.rotationWidth); I("rotationDirection", a.rotationDirection);
        I("rotationHoldLimit", a.rotationHoldLimit);
        B("rotationDropWTW", a.rotationDropWTW); I("rotationDropTileId", a.rotationDropTileId);
        I("rotationDoorBlockId", a.rotationDoorBlockId); I("rotationDoorDelayMs", a.rotationDoorDelayMs);
        I("rotationToDrop", a.rotationToDrop); I("rotationToGet", a.rotationToGet);
        B("fishingEnabled", a.fishingEnabled); I("fishingCastDelayMs", a.fishingCastDelayMs);
        I("fishingReelDelayMs", a.fishingReelDelayMs); B("chemystechEnabled", a.chemystechEnabled);
        I("chemystechStepDelayMs", a.chemystechStepDelayMs); I("chemystechMaxRounds", a.chemystechMaxRounds);
        B("wolfEnabled", a.wolfEnabled); I("wolfAttackDelayMs", a.wolfAttackDelayMs);
        I("wolfSearchRadius", a.wolfSearchRadius);
        B("autoDisconnect", a.autoDisconnect); B("autoDisconnectWhenMods", a.autoDisconnectWhenMods);
        B("autoAcceptAccess", a.autoAcceptAccess); B("autoLeave", a.autoLeave); I("debugMask", a.debugMask);
        B("autoReconnect", a.autoReconnect);
        B("spamEnabled", a.spamEnabled); I("spamDelayMs", a.spamDelayMs);
        S("spamText1", a.spamText1); S("spamText2", a.spamText2);
        S("spamText3", a.spamText3); S("spamText4", a.spamText4);
        B("moveEnabled", a.moveEnabled); I("moveTargetX", a.moveTargetX);
        I("moveTargetY", a.moveTargetY); I("moveStepDelayMs", a.moveStepDelayMs);
        I("moveItemId", a.moveItemId); S("moveInputWorld", a.moveInputWorld);
        S("moveOutputWorld", a.moveOutputWorld); B("moveDropHorizontal", a.moveDropMode == 1);
        I("moveDropMode", a.moveDropMode);
        B("plantEnabled", a.plantEnabled); I("plantSeedId", a.plantSeedId);
        S("plantWorld", a.plantWorld); S("plantStorageWorld", a.plantStorageWorld);
        I("plantDelayMs", a.plantDelayMs); I("plantStorageDelayMs", a.plantStorageDelayMs);
        B("harvestEnabled", a.harvestEnabled); B("harvestOnly", a.harvestOnly);
        I("harvestTreeId", a.harvestTreeId);
        S("harvestWorld", a.harvestWorld); S("harvestStorageWorld", a.harvestStorageWorld);
        I("harvestDelayMs", a.harvestDelayMs);
        B("geigerEnabled", a.geigerEnabled); S("geigerHuntWorlds", a.geigerHuntWorlds);
        S("geigerDepotWorlds", a.geigerDepotWorlds); S("geigerPickupWorlds", a.geigerPickupWorlds);
        I("geigerItemId", a.geigerItemId); B("geigerWear", a.geigerWear);
        I("geigerRechargeMin", a.geigerRechargeMin); I("geigerSignalWaitMs", a.geigerSignalWaitMs);
        I("geigerSettleMs", a.geigerSettleMs); I("geigerMaxSteps", a.geigerMaxSteps);
        I("geigerPickupScanMs", a.geigerPickupScanMs); I("geigerPickupEmptyScans", a.geigerPickupEmptyScans);
        I("geigerMinY", a.geigerMinY); I("geigerMaxY", a.geigerMaxY);
        I("geigerWorldWidth", a.geigerWorldWidth); S("geigerDropIds", a.geigerDropIds);
        B("ghostEnabled", a.ghostEnabled); I("ghostNpcType", a.ghostNpcType);
        I("ghostTrapItemId", a.ghostTrapItemId); I("ghostRewardItemId", a.ghostRewardItemId);
        I("ghostPlaceOffsetY", a.ghostPlaceOffsetY); I("ghostMoveDelayMs", a.ghostMoveDelayMs);
        I("ghostPunchDelayMs", a.ghostPunchDelayMs); I("ghostPlaceDelayMs", a.ghostPlaceDelayMs);
        S("ghostWorld", a.ghostWorld); S("ghostStorageWorld", a.ghostStorageWorld);
        json += "    {\n";
        for (std::size_t i = 0; i < kv.size(); ++i) {
            json += "      " + kv[i] + (i + 1 < kv.size() ? "," : "") + "\n";
        }
        json += "    }" + std::string(bi + 1 < bots.size() ? "," : "") + "\n";
    }
    json += "  ]\n}\n";
    FILE* fp = nullptr;
    if (fopen_s(&fp, BotJsonPath().c_str(), "wb") != 0 || !fp) {
        if (errOut) *errOut = "failed to write bot.json";
        return false;
    }
    fwrite(json.data(), 1, json.size(), fp);
    fclose(fp);
    return true;
}

int StoreLoadBots(std::string* errOut) {
    auto& mgr = MultiBotManager::Get();
    FILE* fp = nullptr;
    if (fopen_s(&fp, BotJsonPath().c_str(), "rb") != 0 || !fp) {
        if (errOut) *errOut = "bot.json not found";
        return 0;
    }
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    std::string text;
    if (sz > 0) { text.resize((std::size_t)sz); fread(text.data(), 1, (std::size_t)sz, fp); }
    fclose(fp);
    if (text.empty()) { if (errOut) *errOut = "bot.json is empty"; return 0; }
    std::size_t arr = text.find("[");
    if (arr == std::string::npos) { if (errOut) *errOut = "invalid bot.json"; return 0; }
    int loaded = 0;
    std::size_t i = arr + 1;
    while (i < text.size()) {
        while (i < text.size() && text[i] != '{' && text[i] != ']') ++i;
        if (i >= text.size() || text[i] == ']') break;
        std::size_t st = i;
        int depth = 0;
        for (; i < text.size(); ++i) {
            if (text[i] == '"') {
                ++i;
                while (i < text.size()) {
                    if (text[i] == '\\' && i + 1 < text.size()) { i += 2; continue; }
                    if (text[i] == '"') break;
                    ++i;
                }
                continue;
            }
            if (text[i] == '{') ++depth;
            else if (text[i] == '}') { --depth; if (depth == 0) { ++i; break; } }
        }
        auto m = ParseFlatJsonObject(text.substr(st, i - st));
        auto gs = [&](const char* k) -> std::string { auto it = m.find(k); return it == m.end() ? std::string() : it->second; };
        auto gi = [&](const char* k, int def) -> int { auto it = m.find(k); return it == m.end() ? def : atoi(it->second.c_str()); };
        auto gb = [&](const char* k, bool def) -> bool { auto it = m.find(k); if (it == m.end()) return def; return it->second == "true" || it->second == "1"; };
        std::string loginMode = gs("loginMode");
        std::string token = gs("token");
        std::string username = gs("username");
        std::string password = gs("password");
        std::string name = gs("name");
        std::string targetWorld = gs("targetWorld");
        bool exists = false;
        for (const auto& b : mgr.GetBots()) {
            if (loginMode == "growid") { if (b.username == username && !username.empty()) { exists = true; break; } }
            else if (b.token == token && !token.empty()) { exists = true; break; }
        }
        if (!exists) {
            if (loginMode == "growid") mgr.AddGrowIdBot(name, username, password);
            else mgr.AddBot(name, token);
            std::size_t idx = mgr.GetBots().size() - 1;
            mgr.SetBotConfig(idx, name, loginMode.empty() ? (token.empty() ? "growid" : "google") : loginMode,
                             token, username, password, targetWorld);
            BotAutomationConfig a;
            a.autoFarm = gb("autoFarm", a.autoFarm); a.autoCollect = gb("autoCollect", a.autoCollect);
            a.antiTakeGems = gb("antiTakeGems", a.antiTakeGems); a.antiGhost = gb("antiGhost", a.antiGhost); a.fastDice = gb("fastDice", a.fastDice);
            a.fishing = gb("fishing", a.fishing); a.pathFinder = gb("pathFinder", a.pathFinder);
            a.put = gb("put", a.put); a.breakBlocks = gb("breakBlocks", a.breakBlocks);
            a.collect = gb("collect", a.collect);
            a.itemId = gi("itemId", a.itemId); a.punchDelayMs = gi("punchDelayMs", a.punchDelayMs);
            a.placeDelayMs = gi("placeDelayMs", a.placeDelayMs);
            a.collectRadius = gi("collectRadius", a.collectRadius); a.collectDelayMs = gi("collectDelayMs", a.collectDelayMs);
            {
                auto box = gs("box");
                std::size_t p = 0; int idx2 = 0;
                while (p <= box.size() && idx2 < 25) {
                    std::size_t c = box.find(',', p);
                    std::string v = box.substr(p, c == std::string::npos ? std::string::npos : c - p);
                    a.box[idx2++] = (v == "1");
                    if (c == std::string::npos) break;
                    p = c + 1;
                }
            }
            a.rotationEnabled = gb("rotationEnabled", a.rotationEnabled);
            a.rotationIntervalSec = gi("rotationIntervalSec", a.rotationIntervalSec);
            a.rotationMode = gi("rotationMode", a.rotationMode);
            a.rotationWorld = gs("rotationWorld"); a.rotationStorageWorld = gs("rotationStorageWorld");
            a.rotationStorageWorldSeed = gs("rotationStorageWorldSeed");
            a.rotationStorageWorldPack = gs("rotationStorageWorldPack");
            a.rotationBlockId = gi("rotationBlockId", a.rotationBlockId);
            a.rotationSeedId = gi("rotationSeedId", a.rotationSeedId);
            a.rotationHits = gi("rotationHits", a.rotationHits);
            a.rotationPlaceDelayMs = gi("rotationPlaceDelayMs", a.rotationPlaceDelayMs);
            a.rotationBreakDelayMs = gi("rotationBreakDelayMs", a.rotationBreakDelayMs);
            a.rotationFloatDelayMs = gi("rotationFloatDelayMs", a.rotationFloatDelayMs);
            a.rotationStaticDelayMs = gi("rotationStaticDelayMs", a.rotationStaticDelayMs);
            a.rotationPnbDelayMs = gi("rotationPnbDelayMs", a.rotationPnbDelayMs);
            a.rotationPlantDelayMs = gi("rotationPlantDelayMs", a.rotationPlantDelayMs);
            a.rotationHarvestDelayMs = gi("rotationHarvestDelayMs", a.rotationHarvestDelayMs);
            a.rotationPunchDelayMs = gi("rotationPunchDelayMs", a.rotationPunchDelayMs);
            a.rotationMaxBlock = gi("rotationMaxBlock", a.rotationMaxBlock);
            a.rotationWidth = gi("rotationWidth", a.rotationWidth);
            a.rotationDirection = gi("rotationDirection", a.rotationDirection);
            a.rotationHoldLimit = gi("rotationHoldLimit", a.rotationHoldLimit);
            a.rotationDropWTW = gb("rotationDropWTW", a.rotationDropWTW);
            a.rotationDropTileId = gi("rotationDropTileId", a.rotationDropTileId);
            a.rotationDoorBlockId = gi("rotationDoorBlockId", a.rotationDoorBlockId);
            a.rotationDoorDelayMs = gi("rotationDoorDelayMs", a.rotationDoorDelayMs);
            a.rotationToDrop = gi("rotationToDrop", a.rotationToDrop);
            a.rotationToGet = gi("rotationToGet", a.rotationToGet);
            a.moveEnabled = gb("moveEnabled", a.moveEnabled);
            a.moveTargetX = gi("moveTargetX", a.moveTargetX);
            a.moveTargetY = gi("moveTargetY", a.moveTargetY);
            a.moveStepDelayMs = gi("moveStepDelayMs", a.moveStepDelayMs);
            a.moveItemId = gi("moveItemId", a.moveItemId);
            a.moveInputWorld = gs("moveInputWorld");
            a.moveOutputWorld = gs("moveOutputWorld");
            a.moveDropHorizontal = gb("moveDropHorizontal", a.moveDropHorizontal);
            a.moveDropMode = gi("moveDropMode", a.moveDropHorizontal ? 1 : 0);
            a.plantEnabled = gb("plantEnabled", a.plantEnabled);
            a.plantSeedId = gi("plantSeedId", a.plantSeedId);
            a.plantWorld = gs("plantWorld"); a.plantStorageWorld = gs("plantStorageWorld");
            a.plantDelayMs = gi("plantDelayMs", a.plantDelayMs);
            a.plantStorageDelayMs = gi("plantStorageDelayMs", a.plantStorageDelayMs);
            a.harvestEnabled = gb("harvestEnabled", a.harvestEnabled);
            a.harvestOnly = gb("harvestOnly", a.harvestOnly);
            a.harvestTreeId = gi("harvestTreeId", a.harvestTreeId);
            a.harvestWorld = gs("harvestWorld"); a.harvestStorageWorld = gs("harvestStorageWorld");
            a.harvestDelayMs = gi("harvestDelayMs", a.harvestDelayMs);
            a.geigerEnabled = gb("geigerEnabled", a.geigerEnabled);
            a.geigerHuntWorlds = gs("geigerHuntWorlds");
            a.geigerDepotWorlds = gs("geigerDepotWorlds");
            a.geigerPickupWorlds = gs("geigerPickupWorlds");
            a.geigerItemId = gi("geigerItemId", a.geigerItemId);
            a.geigerWear = gb("geigerWear", a.geigerWear);
            a.geigerRechargeMin = gi("geigerRechargeMin", a.geigerRechargeMin);
            a.geigerSignalWaitMs = gi("geigerSignalWaitMs", a.geigerSignalWaitMs);
            a.geigerSettleMs = gi("geigerSettleMs", a.geigerSettleMs);
            a.geigerMaxSteps = gi("geigerMaxSteps", a.geigerMaxSteps);
            a.geigerPickupScanMs = gi("geigerPickupScanMs", a.geigerPickupScanMs);
            a.geigerPickupEmptyScans = gi("geigerPickupEmptyScans", a.geigerPickupEmptyScans);
            a.geigerMinY = gi("geigerMinY", a.geigerMinY);
            a.geigerMaxY = gi("geigerMaxY", a.geigerMaxY);
            a.geigerWorldWidth = gi("geigerWorldWidth", a.geigerWorldWidth);
            a.geigerDropIds = gs("geigerDropIds");
            a.ghostEnabled = gb("ghostEnabled", a.ghostEnabled);
            a.ghostNpcType = gi("ghostNpcType", a.ghostNpcType);
            a.ghostTrapItemId = gi("ghostTrapItemId", a.ghostTrapItemId);
            a.ghostRewardItemId = gi("ghostRewardItemId", a.ghostRewardItemId);
            a.ghostPlaceOffsetY = gi("ghostPlaceOffsetY", a.ghostPlaceOffsetY);
            a.ghostMoveDelayMs = gi("ghostMoveDelayMs", a.ghostMoveDelayMs);
            a.ghostPunchDelayMs = gi("ghostPunchDelayMs", a.ghostPunchDelayMs);
            a.ghostPlaceDelayMs = gi("ghostPlaceDelayMs", a.ghostPlaceDelayMs);
            a.ghostWorld = gs("ghostWorld");
            a.ghostStorageWorld = gs("ghostStorageWorld");
            a.fishingEnabled = gb("fishingEnabled", a.fishingEnabled);
            a.fishingCastDelayMs = gi("fishingCastDelayMs", a.fishingCastDelayMs);
            a.fishingReelDelayMs = gi("fishingReelDelayMs", a.fishingReelDelayMs);
            a.chemystechEnabled = gb("chemystechEnabled", a.chemystechEnabled);
            a.chemystechStepDelayMs = gi("chemystechStepDelayMs", a.chemystechStepDelayMs);
            a.chemystechMaxRounds = gi("chemystechMaxRounds", a.chemystechMaxRounds);
            a.wolfEnabled = gb("wolfEnabled", a.wolfEnabled);
            a.wolfAttackDelayMs = gi("wolfAttackDelayMs", a.wolfAttackDelayMs);
            a.wolfSearchRadius = gi("wolfSearchRadius", a.wolfSearchRadius);
            a.autoDisconnect = gb("autoDisconnect", a.autoDisconnect);
            a.autoDisconnectWhenMods = gb("autoDisconnectWhenMods", a.autoDisconnectWhenMods);
            a.autoAcceptAccess = gb("autoAcceptAccess", a.autoAcceptAccess);
            a.autoLeave = gb("autoLeave", a.autoLeave);
            a.debugMask = gi("debugMask", a.debugMask);
            a.autoReconnect = gb("autoReconnect", a.autoReconnect);
            a.spamEnabled = gb("spamEnabled", a.spamEnabled);
            a.spamDelayMs = gi("spamDelayMs", a.spamDelayMs);
            a.spamText1 = gs("spamText1"); a.spamText2 = gs("spamText2");
            a.spamText3 = gs("spamText3"); a.spamText4 = gs("spamText4");
            mgr.SetBotAutomation(idx, a);
            mgr.SetBotLuaScript(idx, gs("luaScript"));
            ++loaded;
        }
        if (i < text.size() && text[i] == ']') break;
    }
    return loaded;
}

}  // namespace di::multibot
