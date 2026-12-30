#include <jni.h>

#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "bot_engine.hpp"
#include "bot_store.hpp"
#include "compat.hpp"
#include "google_browser.hpp"
#include "gt_http.hpp"
#include "gt_login.hpp"
#include "gt_protocol.hpp"
#include "itemdb.hpp"
#include "jni_util.hpp"
#include "mini_json.hpp"
#include "multibot_manager.hpp"

using namespace di::multibot;

namespace {

std::string Js(JNIEnv* env, jstring s) { return di::android::FromJString(env, s); }
jstring JsOut(JNIEnv* env, const std::string& s) { return di::android::ToJString(env, s); }

std::string AutomationToJson(const BotAutomationConfig& a) {
    std::string j = "{";
    auto B = [&](const char* k, bool v) { j += "\""; j += k; j += "\":"; j += (v ? "true" : "false"); j += ","; };
    auto I = [&](const char* k, int v) { j += "\""; j += k; j += "\":"; j += std::to_string(v); j += ","; };
    auto S = [&](const char* k, const std::string& v) {
        j += "\""; j += k; j += "\":\""; j += JsonEscapeStr(v); j += "\",";
    };
    B("autoFarm", a.autoFarm); B("autoCollect", a.autoCollect); B("antiTakeGems", a.antiTakeGems);
    B("antiTakeItems", a.antiTakeItems); S("antiTakeItemIds", a.antiTakeItemIds);
    B("antiGhost", a.antiGhost);
    B("pathFinder", a.pathFinder); S("pnbSeedStorage", a.pnbSeedStorage);
    I("pnbPosX", a.pnbPosX); I("pnbPosY", a.pnbPosY);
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
    B("autoDisconnect", a.autoDisconnect); B("autoDisconnectWhenMods", a.autoDisconnectWhenMods);
    B("autoAcceptAccess", a.autoAcceptAccess); B("autoLeave", a.autoLeave); I("debugMask", a.debugMask);
    B("autoReconnect", a.autoReconnect);
    B("spamEnabled", a.spamEnabled); I("spamDelayMs", a.spamDelayMs);
    S("spamText1", a.spamText1); S("spamText2", a.spamText2);
    S("spamText3", a.spamText3); S("spamText4", a.spamText4);
    B("bfIdEnabled", a.bfIdEnabled); S("bfIdWorld", a.bfIdWorld);
    S("bfIdWebhook", a.bfIdWebhook); S("bfIdWordlist", a.bfIdWordlist);
    B("moveEnabled", a.moveEnabled); B("moveRestock", a.moveRestock); I("moveTargetX", a.moveTargetX);
    I("moveTargetY", a.moveTargetY); I("moveStepDelayMs", a.moveStepDelayMs);
    I("moveItemId", a.moveItemId); S("moveInputWorld", a.moveInputWorld);
    S("moveOutputWorld", a.moveOutputWorld); B("moveDropHorizontal", a.moveDropMode == 1);
    I("moveDropMode", a.moveDropMode);
    B("plantEnabled", a.plantEnabled); I("plantSeedId", a.plantSeedId);
    S("plantWorld", a.plantWorld); S("plantWorlds", a.plantWorlds); S("plantStorageWorld", a.plantStorageWorld);
    I("plantDelayMs", a.plantDelayMs); I("plantStorageDelayMs", a.plantStorageDelayMs);
    B("harvestEnabled", a.harvestEnabled); B("harvestOnly", a.harvestOnly);
    I("harvestTreeId", a.harvestTreeId);
    S("harvestWorld", a.harvestWorld); S("harvestWorlds", a.harvestWorlds); S("harvestStorageWorld", a.harvestStorageWorld);
    I("harvestDelayMs", a.harvestDelayMs); B("harvestTrash", a.harvestTrash); B("harvestUseFuel", a.harvestUseFuel);
    B("geigerEnabled", a.geigerEnabled); S("geigerHuntWorlds", a.geigerHuntWorlds);
    S("geigerDepotWorlds", a.geigerDepotWorlds); S("geigerPickupWorlds", a.geigerPickupWorlds);
    I("geigerItemId", a.geigerItemId); B("geigerWear", a.geigerWear);
    I("geigerRechargeMin", a.geigerRechargeMin); I("geigerSignalWaitMs", a.geigerSignalWaitMs);
    I("geigerSettleMs", a.geigerSettleMs); I("geigerMaxSteps", a.geigerMaxSteps);
    I("geigerPickupScanMs", a.geigerPickupScanMs); I("geigerPickupEmptyScans", a.geigerPickupEmptyScans);
    I("geigerMinY", a.geigerMinY); I("geigerMaxY", a.geigerMaxY);
    I("geigerWorldWidth", a.geigerWorldWidth); S("geigerDropIds", a.geigerDropIds);
    S("geigerWebhook", a.geigerWebhook);
    B("ghostEnabled", a.ghostEnabled); I("ghostNpcType", a.ghostNpcType);
    I("ghostTrapItemId", a.ghostTrapItemId); I("ghostRewardItemId", a.ghostRewardItemId);
    I("ghostPlaceOffsetY", a.ghostPlaceOffsetY); I("ghostMoveDelayMs", a.ghostMoveDelayMs);
    I("ghostPunchDelayMs", a.ghostPunchDelayMs); I("ghostPlaceDelayMs", a.ghostPlaceDelayMs);
    S("ghostWorld", a.ghostWorld); S("ghostStorageWorld", a.ghostStorageWorld); S("ghostJarWorld", a.ghostJarWorld);
    if (!j.empty() && j.back() == ',') j.pop_back();
    j += "}";
    return j;
}

BotAutomationConfig AutomationFromJson(const std::string& json) {
    auto m = ParseFlatJsonObject(json);
    BotAutomationConfig a;
    a.autoFarm = JsonBool(m, "autoFarm", a.autoFarm);
    a.autoCollect = JsonBool(m, "autoCollect", a.autoCollect);
    a.antiTakeGems = JsonBool(m, "antiTakeGems", a.antiTakeGems);
    a.antiTakeItems = JsonBool(m, "antiTakeItems", a.antiTakeItems);
    a.antiTakeItemIds = JsonStr(m, "antiTakeItemIds", a.antiTakeItemIds);
    a.antiGhost = JsonBool(m, "antiGhost", a.antiGhost);
    a.pathFinder = JsonBool(m, "pathFinder", a.pathFinder);
    a.pnbSeedStorage = JsonStr(m, "pnbSeedStorage", a.pnbSeedStorage);
    a.pnbPosX = JsonInt(m, "pnbPosX", a.pnbPosX);
    a.pnbPosY = JsonInt(m, "pnbPosY", a.pnbPosY);
    a.put = JsonBool(m, "put", a.put);
    a.breakBlocks = JsonBool(m, "breakBlocks", a.breakBlocks);
    a.collect = JsonBool(m, "collect", a.collect);
    a.itemId = JsonInt(m, "itemId", a.itemId);
    a.punchDelayMs = JsonInt(m, "punchDelayMs", a.punchDelayMs);
    a.placeDelayMs = JsonInt(m, "placeDelayMs", a.placeDelayMs);
    a.collectRadius = JsonInt(m, "collectRadius", a.collectRadius);
    a.collectDelayMs = JsonInt(m, "collectDelayMs", a.collectDelayMs);
    {
        std::string box = JsonStr(m, "box");
        std::size_t p = 0;
        int idx = 0;
        while (p <= box.size() && idx < 25) {
            std::size_t c = box.find(',', p);
            std::string v = box.substr(p, c == std::string::npos ? std::string::npos : c - p);
            a.box[idx++] = (v == "1" || v == "true");
            if (c == std::string::npos) break;
            p = c + 1;
        }
    }
    a.rotationEnabled = JsonBool(m, "rotationEnabled", a.rotationEnabled);
    a.rotationIntervalSec = JsonInt(m, "rotationIntervalSec", a.rotationIntervalSec);
    a.rotationMode = JsonInt(m, "rotationMode", a.rotationMode);
    a.rotationWorld = JsonStr(m, "rotationWorld", a.rotationWorld);
    a.rotationStorageWorld = JsonStr(m, "rotationStorageWorld", a.rotationStorageWorld);
    a.rotationStorageWorldSeed = JsonStr(m, "rotationStorageWorldSeed", a.rotationStorageWorldSeed);
    a.rotationStorageWorldPack = JsonStr(m, "rotationStorageWorldPack", a.rotationStorageWorldPack);
    a.rotationBlockId = JsonInt(m, "rotationBlockId", a.rotationBlockId);
    a.rotationSeedId = JsonInt(m, "rotationSeedId", a.rotationSeedId);
    a.rotationHits = JsonInt(m, "rotationHits", a.rotationHits);
    a.rotationPlaceDelayMs = JsonInt(m, "rotationPlaceDelayMs", a.rotationPlaceDelayMs);
    a.rotationBreakDelayMs = JsonInt(m, "rotationBreakDelayMs", a.rotationBreakDelayMs);
    a.rotationFloatDelayMs = JsonInt(m, "rotationFloatDelayMs", a.rotationFloatDelayMs);
    a.rotationStaticDelayMs = JsonInt(m, "rotationStaticDelayMs", a.rotationStaticDelayMs);
    a.rotationPnbDelayMs = JsonInt(m, "rotationPnbDelayMs", a.rotationPnbDelayMs);
    a.rotationPlantDelayMs = JsonInt(m, "rotationPlantDelayMs", a.rotationPlantDelayMs);
    a.rotationHarvestDelayMs = JsonInt(m, "rotationHarvestDelayMs", a.rotationHarvestDelayMs);
    a.rotationPunchDelayMs = JsonInt(m, "rotationPunchDelayMs", a.rotationPunchDelayMs);
    a.rotationMaxBlock = JsonInt(m, "rotationMaxBlock", a.rotationMaxBlock);
    a.rotationWidth = JsonInt(m, "rotationWidth", a.rotationWidth);
    a.rotationDirection = JsonInt(m, "rotationDirection", a.rotationDirection);
    a.rotationHoldLimit = JsonInt(m, "rotationHoldLimit", a.rotationHoldLimit);
    a.rotationDropWTW = JsonBool(m, "rotationDropWTW", a.rotationDropWTW);
    a.rotationDropTileId = JsonInt(m, "rotationDropTileId", a.rotationDropTileId);
    a.rotationDoorBlockId = JsonInt(m, "rotationDoorBlockId", a.rotationDoorBlockId);
    a.rotationDoorDelayMs = JsonInt(m, "rotationDoorDelayMs", a.rotationDoorDelayMs);
    a.rotationToDrop = JsonInt(m, "rotationToDrop", a.rotationToDrop);
    a.rotationToGet = JsonInt(m, "rotationToGet", a.rotationToGet);
    a.autoDisconnect = JsonBool(m, "autoDisconnect", a.autoDisconnect);
    a.autoDisconnectWhenMods = JsonBool(m, "autoDisconnectWhenMods", a.autoDisconnectWhenMods);
    a.autoAcceptAccess = JsonBool(m, "autoAcceptAccess", a.autoAcceptAccess);
    a.autoLeave = JsonBool(m, "autoLeave", a.autoLeave);
    a.debugMask = JsonInt(m, "debugMask", a.debugMask);
    a.autoReconnect = JsonBool(m, "autoReconnect", a.autoReconnect);
    a.spamEnabled = JsonBool(m, "spamEnabled", a.spamEnabled);
    a.spamDelayMs = JsonInt(m, "spamDelayMs", a.spamDelayMs);
    a.spamText1 = JsonStr(m, "spamText1", a.spamText1);
    a.spamText2 = JsonStr(m, "spamText2", a.spamText2);
    a.spamText3 = JsonStr(m, "spamText3", a.spamText3);
    a.spamText4 = JsonStr(m, "spamText4", a.spamText4);
    a.bfIdEnabled = JsonBool(m, "bfIdEnabled", a.bfIdEnabled);
    a.bfIdWorld = JsonStr(m, "bfIdWorld", a.bfIdWorld);
    a.bfIdWebhook = JsonStr(m, "bfIdWebhook", a.bfIdWebhook);
    a.bfIdWordlist = JsonStr(m, "bfIdWordlist", a.bfIdWordlist);
    a.moveEnabled = JsonBool(m, "moveEnabled", a.moveEnabled);
    a.moveRestock = JsonBool(m, "moveRestock", a.moveRestock);
    a.moveTargetX = JsonInt(m, "moveTargetX", a.moveTargetX);
    a.moveTargetY = JsonInt(m, "moveTargetY", a.moveTargetY);
    a.moveStepDelayMs = JsonInt(m, "moveStepDelayMs", a.moveStepDelayMs);
    a.moveItemId = JsonInt(m, "moveItemId", a.moveItemId);
    a.moveInputWorld = JsonStr(m, "moveInputWorld", a.moveInputWorld);
    a.moveOutputWorld = JsonStr(m, "moveOutputWorld", a.moveOutputWorld);
    a.moveDropHorizontal = JsonBool(m, "moveDropHorizontal", a.moveDropHorizontal);
    a.moveDropMode = JsonInt(m, "moveDropMode", a.moveDropHorizontal ? 1 : 0);
    a.plantEnabled = JsonBool(m, "plantEnabled", a.plantEnabled);
    a.plantSeedId = JsonInt(m, "plantSeedId", a.plantSeedId);
    a.plantWorld = JsonStr(m, "plantWorld", a.plantWorld);
    a.plantWorlds = JsonStr(m, "plantWorlds", a.plantWorlds);
    a.plantStorageWorld = JsonStr(m, "plantStorageWorld", a.plantStorageWorld);
    a.plantDelayMs = JsonInt(m, "plantDelayMs", a.plantDelayMs);
    a.plantStorageDelayMs = JsonInt(m, "plantStorageDelayMs", a.plantStorageDelayMs);
    a.harvestEnabled = JsonBool(m, "harvestEnabled", a.harvestEnabled);
    a.harvestOnly = JsonBool(m, "harvestOnly", a.harvestOnly);
    a.harvestTreeId = JsonInt(m, "harvestTreeId", a.harvestTreeId);
    a.harvestWorld = JsonStr(m, "harvestWorld", a.harvestWorld);
    a.harvestWorlds = JsonStr(m, "harvestWorlds", a.harvestWorlds);
    a.harvestStorageWorld = JsonStr(m, "harvestStorageWorld", a.harvestStorageWorld);
    a.harvestDelayMs = JsonInt(m, "harvestDelayMs", a.harvestDelayMs);
    a.harvestTrash = JsonBool(m, "harvestTrash", a.harvestTrash);
    a.harvestUseFuel = JsonBool(m, "harvestUseFuel", a.harvestUseFuel);
    a.geigerEnabled = JsonBool(m, "geigerEnabled", a.geigerEnabled);
    a.geigerHuntWorlds = JsonStr(m, "geigerHuntWorlds", a.geigerHuntWorlds);
    a.geigerDepotWorlds = JsonStr(m, "geigerDepotWorlds", a.geigerDepotWorlds);
    a.geigerPickupWorlds = JsonStr(m, "geigerPickupWorlds", a.geigerPickupWorlds);
    a.geigerItemId = JsonInt(m, "geigerItemId", a.geigerItemId);
    a.geigerWear = JsonBool(m, "geigerWear", a.geigerWear);
    a.geigerRechargeMin = JsonInt(m, "geigerRechargeMin", a.geigerRechargeMin);
    a.geigerSignalWaitMs = JsonInt(m, "geigerSignalWaitMs", a.geigerSignalWaitMs);
    a.geigerSettleMs = JsonInt(m, "geigerSettleMs", a.geigerSettleMs);
    a.geigerMaxSteps = JsonInt(m, "geigerMaxSteps", a.geigerMaxSteps);
    a.geigerPickupScanMs = JsonInt(m, "geigerPickupScanMs", a.geigerPickupScanMs);
    a.geigerPickupEmptyScans = JsonInt(m, "geigerPickupEmptyScans", a.geigerPickupEmptyScans);
    a.geigerMinY = JsonInt(m, "geigerMinY", a.geigerMinY);
    a.geigerMaxY = JsonInt(m, "geigerMaxY", a.geigerMaxY);
    a.geigerWorldWidth = JsonInt(m, "geigerWorldWidth", a.geigerWorldWidth);
    a.geigerDropIds = JsonStr(m, "geigerDropIds", a.geigerDropIds);
    a.geigerWebhook = JsonStr(m, "geigerWebhook", a.geigerWebhook);
    a.ghostEnabled = JsonBool(m, "ghostEnabled", a.ghostEnabled);
    a.ghostNpcType = JsonInt(m, "ghostNpcType", a.ghostNpcType);
    a.ghostTrapItemId = JsonInt(m, "ghostTrapItemId", a.ghostTrapItemId);
    a.ghostRewardItemId = JsonInt(m, "ghostRewardItemId", a.ghostRewardItemId);
    a.ghostPlaceOffsetY = JsonInt(m, "ghostPlaceOffsetY", a.ghostPlaceOffsetY);
    a.ghostMoveDelayMs = JsonInt(m, "ghostMoveDelayMs", a.ghostMoveDelayMs);
    a.ghostPunchDelayMs = JsonInt(m, "ghostPunchDelayMs", a.ghostPunchDelayMs);
    a.ghostPlaceDelayMs = JsonInt(m, "ghostPlaceDelayMs", a.ghostPlaceDelayMs);
    a.ghostWorld = JsonStr(m, "ghostWorld", a.ghostWorld);
    a.ghostStorageWorld = JsonStr(m, "ghostStorageWorld", a.ghostStorageWorld);
    a.ghostJarWorld = JsonStr(m, "ghostJarWorld", a.ghostJarWorld);
    return a;
}

std::string JsonNum(float v) {
    if (!std::isfinite(v)) return "0";
    return std::to_string(v);
}

BotAutomationConfig ApplyAutomationPatch(const BotAutomationConfig& cur, const std::string& patchJson) {
    auto patch = ParseFlatJsonObject(patchJson);
    if (patch.empty()) return cur;
    auto merged = ParseFlatJsonObject(AutomationToJson(cur));
    for (const auto& kv : patch) merged[kv.first] = kv.second;
    std::string mergedJson = "{";
    bool first = true;
    for (const auto& kv : merged) {
        if (!first) mergedJson += ",";
        first = false;
        mergedJson += "\"";
        mergedJson += kv.first;
        mergedJson += "\":\"";
        mergedJson += JsonEscapeStr(kv.second);
        mergedJson += "\"";
    }
    mergedJson += "}";
    return AutomationFromJson(mergedJson);
}

std::string BuildSnapshot() {
    auto& mgr = MultiBotManager::Get();
    std::lock_guard<std::recursive_mutex> lock(mgr.BotsMutex());
    mgr.SyncDisplayNames();
    auto& bots = mgr.GetBots();
    std::string j = "{\"bots\":[";
    for (std::size_t i = 0; i < bots.size(); ++i) {
        const auto& bot = bots[i];
        if (i) j += ",";
        bool running = false, luaRunning = false, inWorld = false;
        int gems = 0, ping = 0;
        int tileX = 0, tileY = 0;
        float posX = 0.0f, posY = 0.0f;
        bool hasPos = false;
        std::string status = "Idle", world, error, luaStatus = "Idle", moduleStatus;
        std::string growId;
        std::string playtime;
        int level = 0;
        std::vector<std::string> logs;
        int worldW = 0, worldH = 0, bfAttempts = 0, bfFound = 0;
        std::string bfStatus, bfLastFound;
        std::vector<uint16_t> tiles, tileBg;
        std::vector<BotPlayerInfo> players;
        std::vector<BotNpcInfo> npcs;
        uint32_t selfNetId = 0;
        std::vector<std::pair<int, int>> inv;
        std::unordered_set<int> active;
        std::vector<BotDropInfo> drops;
        std::string debugText;
        if (bot.runtime) {
            running = bot.runtime->running.load();
            luaRunning = bot.runtime->luaRunning.load();
            debugText = bot.runtime->GetDebugLog();
            if (debugText.size() > 12000) debugText.erase(0, debugText.size() - 12000);
            std::lock_guard<std::mutex> lk(bot.runtime->mu);
            inWorld = bot.runtime->inWorld;
            gems = bot.runtime->gems;
            ping = bot.runtime->ping;
            status = bot.runtime->status;
            moduleStatus = bot.runtime->moduleStatus;
            world = bot.runtime->world;
            error = bot.runtime->error;
            luaStatus = bot.runtime->luaStatus;
            growId = bot.runtime->growId;
            playtime = bot.runtime->playtime;
            level = bot.runtime->level;
            tileX = bot.runtime->localTileX;
            tileY = bot.runtime->localTileY;
            posX = bot.runtime->posX;
            posY = bot.runtime->posY;
            hasPos = bot.runtime->hasPos;
            logs.assign(bot.runtime->logs.begin(), bot.runtime->logs.end());
            worldW = bot.runtime->worldWidth;
            worldH = bot.runtime->worldHeight;
            bfStatus = bot.runtime->bfStatus;
            bfAttempts = bot.runtime->bfAttempts;
            bfFound = bot.runtime->bfFound;
            bfLastFound = bot.runtime->bfLastFound;
            tiles = bot.runtime->tiles;
            tileBg = bot.runtime->tileBg;
            players = bot.runtime->players;
            npcs = bot.runtime->npcs;
            selfNetId = bot.runtime->selfNetId;
            inv.assign(bot.runtime->inventory.begin(), bot.runtime->inventory.end());
            active = bot.runtime->inventoryActive;
            drops = bot.runtime->drops;
        }
        j += "{";
        j += "\"id\":" + std::to_string(bot.id) + ",";
        j += "\"name\":\"" + JsonEscapeStr(bot.name) + "\",";
        j += "\"loginMode\":\"" + JsonEscapeStr(bot.loginMode) + "\",";
        j += "\"token\":\"" + JsonEscapeStr(bot.token) + "\",";
        j += "\"username\":\"" + JsonEscapeStr(bot.username) + "\",";
        j += "\"password\":\"" + JsonEscapeStr(bot.password) + "\",";
        j += "\"targetWorld\":\"" + JsonEscapeStr(bot.targetWorld) + "\",";
        j += "\"proxy\":\"" + JsonEscapeStr(bot.proxy) + "\",";
        j += "\"luaScript\":\"" + JsonEscapeStr(bot.luaScript) + "\",";
        j += "\"automation\":" + AutomationToJson(bot.automation) + ",";
        j += "\"runtime\":{";
        j += "\"running\":" + std::string(running ? "true" : "false") + ",";
        j += "\"luaRunning\":" + std::string(luaRunning ? "true" : "false") + ",";
        j += "\"inWorld\":" + std::string(inWorld ? "true" : "false") + ",";
        j += "\"status\":\"" + JsonEscapeStr(status) + "\",";
        j += "\"moduleStatus\":\"" + JsonEscapeStr(moduleStatus) + "\",";
        j += "\"world\":\"" + JsonEscapeStr(world) + "\",";
        j += "\"error\":\"" + JsonEscapeStr(error) + "\",";
        j += "\"luaStatus\":\"" + JsonEscapeStr(luaStatus) + "\",";
        j += "\"gems\":" + std::to_string(gems) + ",";
        j += "\"ping\":" + std::to_string(ping) + ",";
        j += "\"growId\":\"" + JsonEscapeStr(growId) + "\",";
        j += "\"playtime\":\"" + JsonEscapeStr(playtime) + "\",";
        j += "\"level\":" + std::to_string(level) + ",";
        j += "\"hasPos\":" + std::string(hasPos ? "true" : "false") + ",";
        j += "\"tileX\":" + std::to_string(tileX) + ",";
        j += "\"tileY\":" + std::to_string(tileY) + ",";
        j += "\"posX\":" + JsonNum(posX) + ",";
        j += "\"posY\":" + JsonNum(posY) + ",";
        j += "\"worldW\":" + std::to_string(worldW) + ",";
        j += "\"worldH\":" + std::to_string(worldH) + ",";
        j += "\"bfStatus\":\"" + JsonEscapeStr(bfStatus) + "\",";
        j += "\"bfAttempts\":" + std::to_string(bfAttempts) + ",";
        j += "\"bfFound\":" + std::to_string(bfFound) + ",";
        j += "\"bfLastFound\":\"" + JsonEscapeStr(bfLastFound) + "\",";
        j += "\"tiles\":[";
        {
            std::size_t limit = tiles.size();
            if (worldW > 0 && worldH > 0) {
                std::size_t expected = static_cast<std::size_t>(worldW) * static_cast<std::size_t>(worldH);
                if (limit > expected) limit = expected;
            }
            for (std::size_t k = 0; k < limit; ++k) {
                if (k) j += ",";
                j += std::to_string(tiles[k]);
            }
        }
        j += "],";
        j += "\"tileBg\":[";
        {
            std::size_t limit = tileBg.size();
            if (worldW > 0 && worldH > 0) {
                std::size_t expected = static_cast<std::size_t>(worldW) * static_cast<std::size_t>(worldH);
                if (limit > expected) limit = expected;
            }
            for (std::size_t k = 0; k < limit; ++k) {
                if (k) j += ",";
                j += std::to_string(tileBg[k]);
            }
        }
        j += "],";
        j += "\"players\":[";
        {
            bool first = true;
            for (const auto& pl : players) {
                if (pl.netId == selfNetId) continue;
                if (!first) j += ",";
                first = false;
                j += "{\"name\":\"" + JsonEscapeStr(pl.name) + "\",\"x\":" + JsonNum(pl.x) +
                     ",\"y\":" + JsonNum(pl.y) + "}";
            }
        }
        j += "],";
        j += "\"npcs\":[";
        {
            bool first = true;
            for (const auto& npc : npcs) {
                if (!first) j += ",";
                first = false;
                j += "{\"type\":" + std::to_string(npc.type) + ",\"x\":" +
                     std::to_string(npc.currentX) + ",\"y\":" + std::to_string(npc.currentY) + "}";
            }
        }
        j += "],";
        j += "\"inventory\":[";
        for (std::size_t k = 0; k < inv.size(); ++k) {
            if (k) j += ",";
            std::string name;
            di::ItemDbName(inv[k].first, &name);
            di::ItemInfoFull info{};
            const bool clothes = di::ItemDbInfo(static_cast<uint32_t>(inv[k].first), &info) && info.Type == 20;
            j += "{\"id\":" + std::to_string(inv[k].first) + ",\"count\":" + std::to_string(inv[k].second) +
                 ",\"name\":\"" + JsonEscapeStr(name) + "\",\"clothes\":" +
                 (clothes ? "true" : "false") + ",\"worn\":" +
                 (active.count(inv[k].first) ? "true" : "false") + "}";
        }
        j += "],";
        j += "\"drops\":[";
        {
            bool first = true;
            for (const auto& d : drops) {
                if (!d.hasPos) continue;
                if (!first) j += ",";
                first = false;
                j += "{\"x\":" + std::to_string(d.x) + ",\"y\":" + std::to_string(d.y) + ",\"item\":" +
                     std::to_string(d.itemId) + "}";
            }
        }
        j += "],";
        j += "\"debug\":\"" + JsonEscapeStr(debugText) + "\",";
        j += "\"logs\":[";
        for (std::size_t k = 0; k < logs.size(); ++k) {
            if (k) j += ",";
            j += "\"" + JsonEscapeStr(logs[k]) + "\"";
        }
        j += "]}";
        j += "}";
    }
    j += "],";
    {
        std::string gStatus = "Idle";
        std::vector<std::string> gLogs;
        if (auto grt = mgr.GetGlobalLuaRuntime()) {
            std::lock_guard<std::mutex> lk(grt->mu);
            gStatus = grt->luaStatus;
            gLogs.assign(grt->logs.begin(), grt->logs.end());
        }
        j += "\"globalLua\":{\"status\":\"" + JsonEscapeStr(gStatus) + "\",\"logs\":[";
        for (std::size_t k = 0; k < gLogs.size(); ++k) {
            if (k) j += ",";
            j += "\"" + JsonEscapeStr(gLogs[k]) + "\"";
        }
        j += "]}";
    }
    j += "}";
    {
        static std::uint64_t lastWrite = 0;
        auto now = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count());
        if (now - lastWrite >= 500) {
            lastWrite = now;
            const std::string& dir = di::DiFilesDir();
            if (!dir.empty()) {
                std::string path = dir + "/live_snapshot.json";
                std::FILE* f = std::fopen(path.c_str(), "wb");
                if (f) {
                    std::fwrite(j.data(), 1, j.size(), f);
                    std::fclose(f);
                }
            }
        }
    }
    return j;
}

}  // namespace

static jboolean JNICALL Jni_init(JNIEnv* env, jclass, jstring jFiles, jstring jCache) {
    std::string files = Js(env, jFiles);
    std::string cache = Js(env, jCache);
    di::DiSetPaths(files, cache);
    bool ok = di::ItemDbLoad((files + "/items.dat").c_str());
    if (!ok) ok = di::ItemDbEnsure(files.c_str());
    DeepestInfoLog("native init: files=%s items=%d", files.c_str(), di::ItemDbCount());
    return ok ? JNI_TRUE : JNI_FALSE;
}

static jstring JNICALL Jni_snapshot(JNIEnv* env, jclass) {
    return JsOut(env, BuildSnapshot());
}

static jint JNICALL Jni_addBot(JNIEnv* env, jclass, jstring jName, jstring jToken) {
    return (jint)MultiBotManager::Get().AddBot(Js(env, jName), Js(env, jToken));
}

static jint JNICALL Jni_addGrowIdBot(JNIEnv* env, jclass, jstring jName, jstring jUser, jstring jPass) {
    return (jint)MultiBotManager::Get().AddGrowIdBot(Js(env, jName), Js(env, jUser), Js(env, jPass));
}

static void JNICALL Jni_setBotConfig(JNIEnv* env, jclass, jint index, jstring jName, jstring jMode,
                                               jstring jToken, jstring jUser, jstring jPass, jstring jTarget) {
    MultiBotManager::Get().SetBotConfig((size_t)index, Js(env, jName), Js(env, jMode), Js(env, jToken),
                                        Js(env, jUser), Js(env, jPass), Js(env, jTarget));
}

static void JNICALL Jni_setBotExtras(JNIEnv* env, jclass, jint index, jstring jProxy,
                                     jstring jOtpSecret) {
    MultiBotManager::Get().SetBotExtras((size_t)index, Js(env, jProxy), Js(env, jOtpSecret));
}

static void JNICALL Jni_setProxyPool(JNIEnv* env, jclass, jstring jPool) {
    MultiBotManager::Get().SetProxyPool(Js(env, jPool));
}

static void JNICALL Jni_removeBot(JNIEnv*, jclass, jint index) {
    MultiBotManager::Get().RemoveBot((size_t)index);
}

static void JNICALL Jni_startBot(JNIEnv*, jclass, jint index) {
    MultiBotManager::Get().StartBot((size_t)index);
}

static void JNICALL Jni_stopBot(JNIEnv*, jclass, jint index) {
    MultiBotManager::Get().StopBot((size_t)index);
}

static void JNICALL Jni_stopAll(JNIEnv*, jclass) {
    MultiBotManager::Get().StopAll();
}

static void JNICALL Jni_warpBot(JNIEnv* env, jclass, jint index, jstring jTarget) {
    MultiBotManager::Get().WarpBot((size_t)index, Js(env, jTarget));
}

static void JNICALL Jni_leaveBot(JNIEnv*, jclass, jint index) {
    MultiBotManager::Get().LeaveBot((size_t)index);
}

static void JNICALL Jni_moveBot(JNIEnv*, jclass, jint index, jint dx, jint dy) {
    MultiBotManager::Get().MoveBot((size_t)index, dx, dy);
}

static void JNICALL Jni_interactBot(JNIEnv*, jclass, jint index) {
    MultiBotManager::Get().InteractBot((size_t)index);
}

static void JNICALL Jni_setBotAutomation(JNIEnv* env, jclass, jint index, jstring jJson) {
    BotAutomationConfig cfg = AutomationFromJson(Js(env, jJson));
    MultiBotManager::Get().SetBotAutomation((size_t)index, cfg);
}

static void JNICALL Jni_patchBotAutomation(JNIEnv* env, jclass, jint index, jstring jPatch) {
    auto& mgr = MultiBotManager::Get();
    auto& bots = mgr.GetBots();
    if (index < 0 || (size_t)index >= bots.size()) return;
    BotAutomationConfig cur = bots[(size_t)index].automation;
    if (bots[(size_t)index].runtime) {
        std::lock_guard<std::mutex> lk(bots[(size_t)index].runtime->mu);
        cur = bots[(size_t)index].runtime->automation;
    }
    BotAutomationConfig next = ApplyAutomationPatch(cur, Js(env, jPatch));
    mgr.SetBotAutomation((size_t)index, next);
}

static void JNICALL Jni_setBotLuaScript(JNIEnv* env, jclass, jint index, jstring jScript) {
    MultiBotManager::Get().SetBotLuaScript((size_t)index, Js(env, jScript));
}

static jboolean JNICALL Jni_runBotLua(JNIEnv* env, jclass, jint index, jstring jScript) {
    bool ok = MultiBotManager::Get().RunBotLua((size_t)index, Js(env, jScript));
    return ok ? JNI_TRUE : JNI_FALSE;
}

static void JNICALL Jni_stopBotLua(JNIEnv*, jclass, jint index) {
    MultiBotManager::Get().StopBotLua((size_t)index);
}

static jboolean JNICALL Jni_runGlobalLua(JNIEnv* env, jclass, jstring jScript) {
    bool ok = MultiBotManager::Get().RunGlobalLua(Js(env, jScript));
    return ok ? JNI_TRUE : JNI_FALSE;
}

static jboolean JNICALL Jni_validateToken(JNIEnv* env, jclass, jstring jToken) {
    std::string err;
    return ParseTokenInput(Js(env, jToken), err).has_value() ? JNI_TRUE : JNI_FALSE;
}

static jstring JNICALL Jni_generateGoogleLink(JNIEnv* env, jclass) {
    GoogleLoginLink link = GenerateGoogleLoginLink();
    std::string j = "{";
    j += "\"url\":\"" + JsonEscapeStr(link.url) + "\",";
    j += "\"rid\":\"" + JsonEscapeStr(link.rid) + "\",";
    j += "\"wk\":\"" + JsonEscapeStr(link.wk) + "\",";
    j += "\"mac\":\"" + JsonEscapeStr(link.mac) + "\",";
    j += "\"error\":\"" + JsonEscapeStr(link.error) + "\"";
    j += "}";
    return JsOut(env, j);
}

static jstring JNICALL Jni_fetchGoogleValidate(JNIEnv* env, jclass, jstring jUrl, jstring jRid,
                                                      jstring jWk) {
    return JsOut(env, FetchGoogleValidate(Js(env, jUrl), Js(env, jRid), Js(env, jWk)));
}

static jstring JNICALL Jni_saveBots(JNIEnv* env, jclass) {
    std::string err;
    bool ok = StoreSaveBots(&err);
    std::string j = std::string("{\"ok\":") + (ok ? "true" : "false") + ",\"error\":\"" + JsonEscapeStr(err) + "\"}";
    return JsOut(env, j);
}

static jstring JNICALL Jni_loadBots(JNIEnv* env, jclass) {
    std::string err;
    int loaded = StoreLoadBots(&err);
    std::string j = "{\"loaded\":" + std::to_string(loaded) + ",\"error\":\"" + JsonEscapeStr(err) + "\"}";
    return JsOut(env, j);
}

static void JNICALL Jni_setScreenSize(JNIEnv*, jclass, jint w, jint h) {
    di::DiSetScreenSize(w, h);
}

static void JNICALL Jni_logBot(JNIEnv* env, jclass, jint index, jstring jMessage) {
    auto& bots = MultiBotManager::Get().GetBots();
    if (index < 0 || (size_t)index >= bots.size()) return;
    if (bots[(size_t)index].runtime) bots[(size_t)index].runtime->Log(Js(env, jMessage));
}

namespace {
void QueueItemDialog(jint index, jint itemId, jint count, bool trash) {
    auto& bots = MultiBotManager::Get().GetBots();
    if (index < 0 || (size_t)index >= bots.size()) return;
    auto& rt = bots[(size_t)index].runtime;
    if (!rt) return;
    if (itemId <= 0) return;
    if (count <= 0) count = 1;
    if (count > 200) count = 200;
    {
        std::lock_guard<std::mutex> lk(rt->mu);
        rt->pendingDialog = trash ? BotPendingDialog::Trash : BotPendingDialog::Drop;
        rt->pendingItemId = static_cast<uint32_t>(itemId);
        rt->pendingCount = static_cast<uint32_t>(count);
    }
    rt->QueueText(2, std::string("action|") + (trash ? "trash" : "drop") + "\n|itemID|" +
                         std::to_string((int)itemId) + "\n");
    rt->Log(std::string(trash ? "Trash " : "Drop ") + std::to_string((int)itemId) + " x" + std::to_string((int)count));
}
}  // namespace

static void JNICALL Jni_dropItem(JNIEnv*, jclass, jint index, jint itemId, jint count) {
    QueueItemDialog(index, itemId, count, false);
}

static void JNICALL Jni_trashItem(JNIEnv*, jclass, jint index, jint itemId, jint count) {
    QueueItemDialog(index, itemId, count, true);
}

namespace {
void QueueWear(jint index, jint itemId, bool wear) {
    auto& bots = MultiBotManager::Get().GetBots();
    if (index < 0 || (size_t)index >= bots.size()) return;
    auto& rt = bots[(size_t)index].runtime;
    if (!rt || itemId <= 0) return;
    GameUpdatePacket pkt{};
    pkt.packetType = static_cast<std::uint8_t>(GamePacketType::ItemActivateRequest);
    pkt.netId = 0xFFFFFFFFu;
    pkt.value = static_cast<std::uint32_t>(itemId);
    rt->QueueRaw(MakeGamePacket(pkt));
    {
        std::lock_guard<std::mutex> lk(rt->mu);
        if (wear) {
            di::ItemInfoFull info{};
            if (di::ItemDbInfo(static_cast<uint32_t>(itemId), &info) &&
                info.Type == 20 && info.ClothingType > 0) {
                for (auto it = rt->inventoryActive.begin(); it != rt->inventoryActive.end();) {
                    di::ItemInfoFull other{};
                    if (*it != itemId &&
                        di::ItemDbInfo(static_cast<uint32_t>(*it), &other) &&
                        other.Type == 20 && other.ClothingType == info.ClothingType) {
                        it = rt->inventoryActive.erase(it);
                    } else {
                        ++it;
                    }
                }
            }
            rt->inventoryActive.insert(itemId);
        } else {
            rt->inventoryActive.erase(itemId);
        }
    }
    rt->Log(std::string(wear ? "Wear " : "Un-wear ") + std::to_string((int)itemId));
}
}  // namespace

static void JNICALL Jni_wearItem(JNIEnv*, jclass, jint index, jint itemId) {
    QueueWear(index, itemId, true);
}

static void JNICALL Jni_unwearItem(JNIEnv*, jclass, jint index, jint itemId) {
    QueueWear(index, itemId, false);
}

static void JNICALL Jni_clearBotDebugLog(JNIEnv*, jclass, jint index) {
    auto& mgr = MultiBotManager::Get();
    auto& bots = mgr.GetBots();
    if (index < 0 || static_cast<std::size_t>(index) >= bots.size()) return;
    auto& bot = bots[static_cast<std::size_t>(index)];
    if (bot.runtime) bot.runtime->ClearDebugLog();
}

static jstring JNICALL Jni_itemDbQuery(JNIEnv* env, jclass, jstring jQuery, jint offset, jint limit) {
    std::string q = Js(env, jQuery);
    while (!q.empty() && ::isspace(static_cast<unsigned char>(q.front()))) q.erase(q.begin());
    while (!q.empty() && ::isspace(static_cast<unsigned char>(q.back()))) q.pop_back();
    int off = offset < 0 ? 0 : static_cast<int>(offset);
    int lim = limit < 1 ? 1 : (limit > 1000 ? 1000 : static_cast<int>(limit));
    std::vector<std::pair<uint32_t, std::string>> matches;
    if (q.empty()) {
        matches = di::ItemDbSearch("", 1000000);
    } else {
        matches = di::ItemDbSearch(q, 1000000);
        bool numeric = true;
        for (char c : q) if (c < '0' || c > '9') { numeric = false; break; }
        if (numeric && q.size() <= 9) {
            uint32_t id = static_cast<uint32_t>(strtoul(q.c_str(), nullptr, 10));
            std::string nm;
            if (di::ItemDbName(id, &nm)) {
                bool dup = false;
                for (const auto& m : matches) if (m.first == id) { dup = true; break; }
                if (!dup) matches.insert(matches.begin(), { id, nm });
            }
        }
    }
    std::string out = "{\"total\":" + std::to_string(static_cast<int>(matches.size())) + ",\"items\":[";
    for (int i = off; i < static_cast<int>(matches.size()) && i < off + lim; ++i) {
        if (i > off) out += ",";
        out += "{\"id\":" + std::to_string(matches[static_cast<size_t>(i)].first) + ",\"name\":\"" +
               JsonEscapeStr(matches[static_cast<size_t>(i)].second) + "\"}";
    }
    out += "]}";
    return JsOut(env, out);
}

namespace {
const JNINativeMethod kNativeMethods[] = {
    {"init", "(Ljava/lang/String;Ljava/lang/String;)Z", reinterpret_cast<void*>(Jni_init)},
    {"snapshot", "()Ljava/lang/String;", reinterpret_cast<void*>(Jni_snapshot)},
    {"addBot", "(Ljava/lang/String;Ljava/lang/String;)I", reinterpret_cast<void*>(Jni_addBot)},
    {"addGrowIdBot", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)I", reinterpret_cast<void*>(Jni_addGrowIdBot)},
    {"setBotConfig", "(ILjava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)V", reinterpret_cast<void*>(Jni_setBotConfig)},
    {"setBotExtras", "(ILjava/lang/String;Ljava/lang/String;)V", reinterpret_cast<void*>(Jni_setBotExtras)},
    {"setProxyPool", "(Ljava/lang/String;)V", reinterpret_cast<void*>(Jni_setProxyPool)},
    {"removeBot", "(I)V", reinterpret_cast<void*>(Jni_removeBot)},
    {"startBot", "(I)V", reinterpret_cast<void*>(Jni_startBot)},
    {"stopBot", "(I)V", reinterpret_cast<void*>(Jni_stopBot)},
    {"stopAll", "()V", reinterpret_cast<void*>(Jni_stopAll)},
    {"warpBot", "(ILjava/lang/String;)V", reinterpret_cast<void*>(Jni_warpBot)},
    {"leaveBot", "(I)V", reinterpret_cast<void*>(Jni_leaveBot)},
    {"moveBot", "(III)V", reinterpret_cast<void*>(Jni_moveBot)},
    {"interactBot", "(I)V", reinterpret_cast<void*>(Jni_interactBot)},
    {"setBotAutomation", "(ILjava/lang/String;)V", reinterpret_cast<void*>(Jni_setBotAutomation)},
    {"patchBotAutomation", "(ILjava/lang/String;)V", reinterpret_cast<void*>(Jni_patchBotAutomation)},
    {"setBotLuaScript", "(ILjava/lang/String;)V", reinterpret_cast<void*>(Jni_setBotLuaScript)},
    {"runBotLua", "(ILjava/lang/String;)Z", reinterpret_cast<void*>(Jni_runBotLua)},
    {"runGlobalLua", "(Ljava/lang/String;)Z", reinterpret_cast<void*>(Jni_runGlobalLua)},
    {"stopBotLua", "(I)V", reinterpret_cast<void*>(Jni_stopBotLua)},
    {"validateToken", "(Ljava/lang/String;)Z", reinterpret_cast<void*>(Jni_validateToken)},
    {"generateGoogleLink", "()Ljava/lang/String;", reinterpret_cast<void*>(Jni_generateGoogleLink)},
    {"fetchGoogleValidate", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;", reinterpret_cast<void*>(Jni_fetchGoogleValidate)},
    {"saveBots", "()Ljava/lang/String;", reinterpret_cast<void*>(Jni_saveBots)},
    {"loadBots", "()Ljava/lang/String;", reinterpret_cast<void*>(Jni_loadBots)},
    {"setScreenSize", "(II)V", reinterpret_cast<void*>(Jni_setScreenSize)},
    {"logBot", "(ILjava/lang/String;)V", reinterpret_cast<void*>(Jni_logBot)},
    {"dropItem", "(III)V", reinterpret_cast<void*>(Jni_dropItem)},
    {"trashItem", "(III)V", reinterpret_cast<void*>(Jni_trashItem)},
    {"wearItem", "(II)V", reinterpret_cast<void*>(Jni_wearItem)},
    {"unwearItem", "(II)V", reinterpret_cast<void*>(Jni_unwearItem)},
    {"itemDbQuery", "(Ljava/lang/String;II)Ljava/lang/String;", reinterpret_cast<void*>(Jni_itemDbQuery)},
    {"clearBotDebugLog", "(I)V", reinterpret_cast<void*>(Jni_clearBotDebugLog)},
};
}  // namespace

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
    di::android::JniSetVm(vm);
    JNIEnv* env = nullptr;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK || !env) return JNI_ERR;
    di::android::JniCacheClasses(env);
    jclass cls = env->FindClass("com/deepest/app/NativeBridge");
    if (!cls) {
        env->ExceptionClear();
        return JNI_ERR;
    }
    const jint reg = env->RegisterNatives(
        cls, kNativeMethods, sizeof(kNativeMethods) / sizeof(kNativeMethods[0]));
    env->DeleteLocalRef(cls);
    if (reg != JNI_OK) {
        env->ExceptionClear();
        return JNI_ERR;
    }
    return JNI_VERSION_1_6;
}
