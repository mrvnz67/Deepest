#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace di::multibot {

struct BotDropInfo {
    uint32_t netId = 0;
    int itemId = 0;
    int x = 0;
    int y = 0;
    float px = 0.0f;
    float py = 0.0f;
    bool hasPos = false;
    int amount = 1;
    int flags = 0;
};

struct Vec2i {
    int x = 0;
    int y = 0;
};

struct Vec4i {
    int x = 0;
    int y = 0;
    int z = 0;
    int w = 0;
};

struct BotTileFlags {
    bool locked = false;
    bool area = false;
    bool flipped = false;
    bool enabled = false;
    bool isPublic = false;
    bool silenced = false;
    bool water = false;
    bool glue = false;
    bool burn = false;
    bool painted = false;
    bool tileExtra = false;
    bool wasSpliced = false;
    bool willSpawnSeedToo = false;
    bool seed = false;
    bool red = false;
    bool green = false;
    bool blue = false;
};

struct BotPlayerInfo {
    uint32_t netId = 0;
    std::string name;
    std::string world;
    std::string country;
    int gems = 0;
    uint32_t userId = 0;
    float x = 0.0f;
    float y = 0.0f;
    float sizeX = 1.0f;
    float sizeY = 1.0f;
    bool facingLeft = false;
    uint32_t flags = 0;
    uint32_t flags2 = 0;
    int hair = 0;
    int shirt = 0;
    int pants = 0;
    int feet = 0;
    int face = 0;
    int hand = 0;
    int back = 0;
    int mask = 0;
    int necklace = 0;
    int ping = 0;
    int punchId = 0;
    int gemsCollected = 0;
    Vec4i skinColor;
    Vec4i quickSlot;
    int backpackSlot = 0;
    int selectedItem = 0;
};

struct BotNpcInfo {
    int id = 0;
    int type = 0;
    int lastUpdate = 0;
    int velocity = 0;
    int currentX = 0;
    int currentY = 0;
    int targetX = 0;
    int targetY = 0;
};

struct BotTileExtraInfo {
    int type = 0;
    int flags = 0;
    bool ready = false;
    float progress = 0.0f;
    int growth = 0;
    int owner = 0;
    int volume = 0;
    int lastUpdate = 0;
    int fruitCount = 0;
    int itemId = 0;
    int itemPrice = 0;
    std::string label;
    std::string padding1;
    std::map<int, int> adminList;
};

enum class BotLuaEventType : uint8_t {
    Text = 0,
    RawIncoming = 1,
    RawOutgoing = 2,
    Varlist = 3,
    JoinWorld = 4,
};

struct BotLuaEvent {
    BotLuaEventType type = BotLuaEventType::Text;
    uint8_t msgType = 2;
    std::array<uint8_t, 56> tank{};
    std::string text;
    std::vector<uint8_t> data;
};

enum class BotPendingDialog : uint8_t {
    None = 0,
    Drop = 1,
    Trash = 2,
    AccessLock = 3,
    AccessOk = 4,
    Vend = 5,
};

struct BotAutomationConfig {
    bool autoFarm = false;
    bool autoCollect = false;
    bool antiTakeGems = false;
    bool antiTakeItems = false;
    std::string antiTakeItemIds;
    bool antiGhost = false;
    bool pathFinder = false;
    std::string pnbSeedStorage;
    int pnbPosX = 0;
    int pnbPosY = 0;
    bool put = true;
    bool breakBlocks = true;
    bool collect = true;
    int itemId = 2;
    int punchDelayMs = 450;
    int placeDelayMs = 400;
    int collectRadius = 10;
    int collectDelayMs = 100;
    bool box[25] = {};

    bool rotationEnabled = false;
    int rotationIntervalSec = 60;
    int rotationMode = 1;
    std::string rotationWorld;
    std::string rotationStorageWorld;
    std::string rotationStorageWorldSeed;
    std::string rotationStorageWorldPack;
    int rotationBlockId = 2;
    int rotationSeedId = 3;
    int rotationHits = 3;
    int rotationPlaceDelayMs = 200;
    int rotationBreakDelayMs = 100;
    int rotationFloatDelayMs = 500;
    int rotationStaticDelayMs = 100;
    int rotationPnbDelayMs = 100;
    int rotationPlantDelayMs = 120;
    int rotationHarvestDelayMs = 150;
    int rotationPunchDelayMs = 120;
    int rotationMaxBlock = 150;
    int rotationWidth = 1;
    int rotationDirection = 0;
    int rotationHoldLimit = 150;
    bool rotationDropWTW = false;
    int rotationDropTileId = 340;
    int rotationDoorBlockId = 12;
    int rotationDoorDelayMs = 1000;
    int rotationToDrop = 5;
    int rotationToGet = 100;

    bool autoDisconnect = false;
    bool autoDisconnectWhenMods = true;
    bool autoAcceptAccess = false;
    bool autoLeave = false;
    int debugMask = 0;
    bool autoReconnect = true;

    bool spamEnabled = false;
    int spamDelayMs = 1500;
    std::string spamText1;
    std::string spamText2;
    std::string spamText3;
    std::string spamText4;

    bool bfIdEnabled = false;
    std::string bfIdWorld;
    std::string bfIdWebhook;
    std::string bfIdWordlist;

    bool moveEnabled = false;
    bool moveRestock = false;
    int moveTargetX = 0;
    int moveTargetY = 0;
    int moveStepDelayMs = 150;
    int moveItemId = 0;
    std::string moveInputWorld;
    std::string moveOutputWorld;
    bool moveDropHorizontal = false;
    int moveDropMode = 0;

    bool plantEnabled = false;
    int plantSeedId = 3;
    std::string plantWorld;
    std::string plantWorlds;
    std::string plantStorageWorld;
    int plantDelayMs = 250;
    int plantStorageDelayMs = 500;

    bool harvestEnabled = false;
    bool harvestOnly = false;
    int harvestTreeId = 3;
    std::string harvestWorld;
    std::string harvestWorlds;
    std::string harvestStorageWorld;
    int harvestDelayMs = 250;
    bool harvestTrash = false;
    bool harvestUseFuel = false;

    bool geigerEnabled = false;
    std::string geigerHuntWorlds;
    std::string geigerDepotWorlds;
    std::string geigerPickupWorlds;
    int geigerItemId = 2204;
    bool geigerWear = true;
    int geigerRechargeMin = 30;
    int geigerSignalWaitMs = 4200;
    int geigerSettleMs = 700;
    int geigerMaxSteps = 70;
    int geigerPickupScanMs = 3000;
    int geigerPickupEmptyScans = 12;
    int geigerMinY = 0;
    int geigerMaxY = 53;
    int geigerWorldWidth = 100;
    std::string geigerDropIds;
    std::string geigerWebhook;

    bool ghostEnabled = false;
    int ghostNpcType = 1;
    int ghostTrapItemId = 3720;
    int ghostRewardItemId = 3722;
    int ghostPlaceOffsetY = 2;
    int ghostMoveDelayMs = 500;
    int ghostPunchDelayMs = 300;
    int ghostPlaceDelayMs = 100;
    std::string ghostWorld;
    std::string ghostStorageWorld;
    std::string ghostJarWorld;
};

struct BotRuntime {
    mutable std::mutex mu;
    std::string accountName;
    std::string growId;
    std::string status = "Idle";
    std::string moduleStatus;
    std::string world;
    std::string error;
    bool loginRejected = false;
    bool autoDisconnected = false;
    int gems = 0;
    int ping = 0;
    bool inWorld = false;
    std::string playtime;
    int level = 0;
    std::vector<std::string> logs;

    std::mutex debugMu;
    std::string debugLog;
    void DebugLog(bool enabled, const std::string& line) {
        if (!enabled) return;
        std::lock_guard<std::mutex> lk(debugMu);
        if (debugLog.size() > 60000) debugLog.erase(0, debugLog.size() - 48000);
        debugLog += line;
        debugLog += '\n';
    }
    std::string GetDebugLog() {
        std::lock_guard<std::mutex> lk(debugMu);
        return debugLog;
    }
    void ClearDebugLog() {
        std::lock_guard<std::mutex> lk(debugMu);
        debugLog.clear();
    }

    BotAutomationConfig automation;
    std::vector<uint16_t> tiles;
    std::vector<uint16_t> tileBg;
    int worldWidth = 0;
    int worldHeight = 0;
    int worldVersion = 0;
    int localTileX = 0;
    int localTileY = 0;
    float posX = 0.0f;
    float posY = 0.0f;
    bool hasPos = false;
    uint32_t selfNetId = 0;
    std::vector<uint16_t> tileFlags;
    std::unordered_map<int, BotTileExtraInfo> tileExtras;
    std::map<int, int> inventory;
    std::unordered_set<int> inventoryActive;
    std::vector<BotDropInfo> drops;
    std::vector<BotPlayerInfo> players;
    std::vector<BotNpcInfo> npcs;
    std::vector<int> cantTakeItems;

    std::string bfStatus;
    int bfAttempts = 0;
    int bfFound = 0;
    std::string bfLastFound;

    BotPendingDialog pendingDialog = BotPendingDialog::None;
    uint32_t pendingItemId = 0;
    uint32_t pendingCount = 1;
    int cameraZoom = 100;
    std::string macAddr;
    std::string gidVal;
    std::string ridVal;
    std::string platformId;
    bool bypassLogon = false;

    bool movePending = false;
    int moveDx = 0;
    int moveDy = 0;
    bool interactPending = false;
    std::deque<std::pair<int, int>> movePath;

    std::mutex luaEventMu;
    std::deque<BotLuaEvent> luaEvents;

    void PushLuaEvent(BotLuaEvent event) {
        std::lock_guard<std::mutex> lk(luaEventMu);
        if (luaEvents.size() >= 4096) luaEvents.pop_front();
        luaEvents.push_back(std::move(event));
    }
    bool PopLuaEvents(std::deque<BotLuaEvent>& out) {
        std::lock_guard<std::mutex> lk(luaEventMu);
        if (luaEvents.empty()) return false;
        out.swap(luaEvents);
        return true;
    }

    std::string luaStatus = "Idle";
    std::atomic<bool> luaRunning{false};
    std::atomic<bool> luaStopRequested{false};

    std::atomic<bool> running{false};
    std::atomic<bool> stopRequested{false};
    std::atomic<bool> warpPending{false};
    std::atomic<bool> manualWarp{false};
    std::string targetWorld;

    // Outbound packet queues for Lua API compatibility
    std::mutex outMu;
    std::vector<std::pair<int, std::string>> outTextPackets;
    std::vector<std::vector<uint8_t>> outRawPackets;

    void QueueText(int type, const std::string& text) {
        std::lock_guard<std::mutex> lk(outMu);
        outTextPackets.push_back({type, text});
    }
    void QueueRaw(const std::vector<uint8_t>& raw) {
        std::lock_guard<std::mutex> lk(outMu);
        outRawPackets.push_back(raw);
    }

    void SetStatus(const std::string& value);
    void SetModuleStatus(const std::string& value);
    void SetWorld(const std::string& value, bool joined);
    void SetError(const std::string& value);
    void SetGems(int value);
    void SetPing(int value);
    void Log(const std::string& message);
    void RequestWarp(const std::string& target, bool manual = false);
    std::string GetTargetWorld() const;
    bool ConsumeWarp(std::string& target);
    void RequestMove(int dx, int dy);
    bool ConsumeMove(int& dx, int& dy);
    void RequestMovePath(const std::vector<std::pair<int, int>>& path);
    bool ConsumeMovePathStep(int& x, int& y);
    void ClearMovePath();
    void RequestInteract();
    bool ConsumeInteract();
};

struct BotAccount {
    std::uint64_t id = 0;
    std::string name;
    std::string loginMode = "google";
    std::string token;
    std::string username;
    std::string password;
    std::string targetWorld;
    std::string proxy;
    std::string otpSecret;
    BotAutomationConfig automation;
    std::string luaScript;
    std::shared_ptr<BotRuntime> runtime;
    std::shared_ptr<std::thread> thread;
    std::shared_ptr<std::atomic<bool>> threadDone;
    std::shared_ptr<std::thread> luaThread;
    std::shared_ptr<std::atomic<bool>> luaDone;
    std::shared_ptr<std::atomic<bool>> luaCancel;
};

class MultiBotManager {
public:
    static MultiBotManager& Get() {
        static MultiBotManager instance;
        return instance;
    }

    ~MultiBotManager();

    size_t AddBot(const std::string& name, const std::string& token);
    size_t AddGrowIdBot(const std::string& name, const std::string& username, const std::string& password);
    void StartBot(size_t index);
    void StopBot(size_t index);
    void RemoveBot(size_t index);
    void StopAll();
    void WarpBot(size_t index, const std::string& targetWorld);
    void LeaveBot(size_t index);
    void SetBotConfig(size_t index, const std::string& name, const std::string& loginMode,
                      const std::string& token, const std::string& username, const std::string& password,
                      const std::string& targetWorld);
    void SetBotExtras(size_t index, const std::string& proxy, const std::string& otpSecret);
    void SetBotProxy(size_t index, const std::string& proxy);
    void SetProxyPool(const std::string& encoded);
    void SetBotAutomation(size_t index, const BotAutomationConfig& config);
    void SetBotLuaScript(size_t index, const std::string& script);
    void SyncDisplayNames();
    void MoveBot(size_t index, int dx, int dy);
    void InteractBot(size_t index);
    bool RunBotLua(size_t index, const std::string& script);
    bool RunGlobalLua(const std::string& script);
    void StopBotLua(size_t index);

    std::vector<BotAccount>& GetBots() { return bots_; }
    std::recursive_mutex& BotsMutex() { return botsMu_; }
    std::shared_ptr<BotRuntime> GetGlobalLuaRuntime() {
        std::lock_guard<std::recursive_mutex> lock(botsMu_);
        return globalLuaRuntime_;
    }

    bool IsListenerRunning() const { return listenerRunning_.load(); }
    void StartClipboardListener();
    void StopClipboardListener();
    void PollClipboard();

    int GetSelectedBotIndex() const { return selectedBotIndex_; }
    void SetSelectedBotIndex(int idx) { selectedBotIndex_ = idx; }

    int GetActiveSubTab() const { return activeSubTab_; }
    void SetActiveSubTab(int tab) { activeSubTab_ = tab; }

private:
    struct RetiredThread {
        std::shared_ptr<std::thread> thread;
        std::shared_ptr<std::atomic<bool>> done;
    };

    struct ProxyPoolEntry {
        std::string raw;
        int maxBots = 5;
    };

    std::string PickProxyLocked() const;

    void RetireThread(std::shared_ptr<std::thread> thread, std::shared_ptr<std::atomic<bool>> done);
    void EnsureReaper();
    std::vector<BotAccount> bots_;
    std::vector<ProxyPoolEntry> proxyPool_;
    std::recursive_mutex botsMu_;
    std::uint64_t nextId_ = 1;
    std::shared_ptr<BotRuntime> globalLuaRuntime_;
    std::shared_ptr<std::thread> globalLuaThread_;
    std::shared_ptr<std::atomic<bool>> globalLuaDone_;
    std::shared_ptr<std::atomic<bool>> globalLuaCancel_;
    std::mutex retireMu_;
    std::vector<RetiredThread> retiring_;
    std::thread reaper_;
    std::atomic<bool> reaperRunning_{false};
    bool reaperStarted_ = false;
    std::atomic<bool> listenerRunning_{false};
    std::unique_ptr<std::thread> listenerThread_;
    std::mutex clipboardMu_;
    std::vector<std::string> clipboardPending_;
    int selectedBotIndex_ = -1;
    int activeSubTab_ = 0;
};

}  // namespace di::multibot

