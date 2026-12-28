#include "multibot_manager.hpp"

#include "bot_engine.hpp"
#include "gt_http.hpp"
#include "gt_login.hpp"
#include "gt_protocol.hpp"
#include "compat.hpp"

#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace di::multibot {

void BotRuntime::SetStatus(const std::string& value) {
    std::lock_guard<std::mutex> lock(mu);
    status = value;
}

void BotRuntime::SetWorld(const std::string& value, bool joined) {
    std::lock_guard<std::mutex> lock(mu);
    world = value;
    inWorld = joined;
}

void BotRuntime::SetError(const std::string& value) {
    std::lock_guard<std::mutex> lock(mu);
    error = value;
}

void BotRuntime::SetGems(int value) {
    std::lock_guard<std::mutex> lock(mu);
    gems = value;
}

void BotRuntime::SetPing(int value) {
    std::lock_guard<std::mutex> lock(mu);
    ping = value;
}

void BotRuntime::Log(const std::string& message) {
    auto now = std::chrono::system_clock::now();
    std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
    localtime_r(&tt, &tm);
    std::ostringstream stamp;
    stamp << std::put_time(&tm, "%H:%M:%S");
    std::string line = "[" + stamp.str() + "] " + message;
    {
        std::lock_guard<std::mutex> lock(mu);
        logs.push_back(line);
        if (logs.size() > 300) logs.erase(logs.begin(), logs.begin() + 50);
    }
    DeepestInfoLog("[MultiBot %s] %s", accountName.c_str(), message.c_str());
}

void BotRuntime::RequestWarp(const std::string& target, bool manual) {
    std::string raw = Trim(target);
    if (raw.empty()) return;
    std::size_t bar = raw.find('|');
    std::string normalized;
    if (bar == std::string::npos) {
        normalized = NormalizeWorldName(raw);
    } else {
        std::string world = NormalizeWorldName(raw.substr(0, bar));
        std::string id = Trim(raw.substr(bar + 1));
        if (world.empty()) return;
        normalized = world;
        if (!id.empty()) normalized += "|" + id;
    }
    if (normalized.empty()) return;
    {
        std::lock_guard<std::mutex> lock(mu);
        targetWorld = normalized;
    }
    manualWarp.store(manual);
    warpPending.store(true);
}

std::string BotRuntime::GetTargetWorld() const {
    std::lock_guard<std::mutex> lock(mu);
    return targetWorld;
}

bool BotRuntime::ConsumeWarp(std::string& target) {
    if (!warpPending.exchange(false)) return false;
    target = GetTargetWorld();
    return !target.empty();
}

void BotRuntime::RequestMove(int dx, int dy) {
    std::lock_guard<std::mutex> lock(mu);
    movePending = true;
    moveDx = dx;
    moveDy = dy;
}

bool BotRuntime::ConsumeMove(int& dx, int& dy) {
    std::lock_guard<std::mutex> lock(mu);
    if (!movePending) return false;
    movePending = false;
    dx = moveDx;
    dy = moveDy;
    return true;
}
void BotRuntime::RequestMovePath(const std::vector<std::pair<int, int>>& path) {
    std::lock_guard<std::mutex> lock(mu);
    movePath.assign(path.begin(), path.end());
}

bool BotRuntime::ConsumeMovePathStep(int& x, int& y) {
    std::lock_guard<std::mutex> lock(mu);
    if (movePath.empty()) return false;
    x = movePath.front().first;
    y = movePath.front().second;
    movePath.pop_front();
    return true;
}

void BotRuntime::ClearMovePath() {
    std::lock_guard<std::mutex> lock(mu);
    movePath.clear();
}

void BotRuntime::RequestInteract() {
    std::lock_guard<std::mutex> lock(mu);
    interactPending = true;
}

bool BotRuntime::ConsumeInteract() {
    std::lock_guard<std::mutex> lock(mu);
    if (!interactPending) return false;
    interactPending = false;
    return true;
}

MultiBotManager::~MultiBotManager() {
    StopAll();
    StopClipboardListener();
    reaperRunning_.store(false);
    if (reaper_.joinable()) {
        try { reaper_.join(); } catch (...) {}
    }
    std::vector<RetiredThread> left;
    {
        std::lock_guard<std::mutex> lock(retireMu_);
        left.swap(retiring_);
    }
    for (auto& r : left) {
        if (!r.thread || !r.thread->joinable()) continue;
        if (r.done && r.done->load()) {
            try { r.thread->join(); } catch (...) {}
        } else {
            r.thread->detach();
        }
    }
}

void MultiBotManager::RetireThread(std::shared_ptr<std::thread> thread,
                                   std::shared_ptr<std::atomic<bool>> done) {
    if (!thread || !thread->joinable()) return;
    if (thread->get_id() == std::this_thread::get_id()) {
        thread->detach();
        return;
    }
    {
        std::lock_guard<std::mutex> lock(retireMu_);
        retiring_.push_back({std::move(thread), std::move(done)});
    }
    EnsureReaper();
}

void MultiBotManager::EnsureReaper() {
    std::lock_guard<std::mutex> lock(retireMu_);
    if (reaperStarted_) return;
    reaperStarted_ = true;
    reaperRunning_.store(true);
    reaper_ = std::thread([this]() {
        while (reaperRunning_.load()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(120));
            std::vector<RetiredThread> ready;
            {
                std::lock_guard<std::mutex> lk(retireMu_);
                for (auto it = retiring_.begin(); it != retiring_.end();) {
                    if (it->done && it->done->load()) {
                        ready.push_back(std::move(*it));
                        it = retiring_.erase(it);
                    } else {
                        ++it;
                    }
                }
            }
            for (auto& r : ready) {
                if (r.thread && r.thread->joinable()) {
                    try { r.thread->join(); } catch (...) {}
                }
            }
        }
    });
}

void MultiBotManager::AddBot(const std::string& name, const std::string& token) {
    BotAccount bot;
    bot.id = nextId_++;
    bot.name = name;
    std::string parseErr;
    auto parsed = ParseTokenInput(token, parseErr);
    if (bot.name.empty()) {
        if (parsed && !parsed->localId.empty()) bot.name = parsed->localId;
        else bot.name = "Bot_" + std::to_string(bot.id);
    }
    bot.loginMode = (parsed && parsed->directLtoken) ? "custom" : "google";
    bot.token = token;
    bot.runtime = std::make_shared<BotRuntime>();
    bot.runtime->accountName = bot.name;
    bot.runtime->macAddr = kDefaultMac;
    bot.runtime->gidVal = kDefaultRid;
    bot.runtime->ridVal = kDefaultRid;
    bots_.push_back(std::move(bot));
}

void MultiBotManager::AddGrowIdBot(const std::string& name, const std::string& username,
                                   const std::string& password) {
    BotAccount bot;
    bot.id = nextId_++;
    bot.name = name.empty() ? (username.empty() ? ("Bot_" + std::to_string(bot.id)) : username) : name;
    bot.loginMode = "growid";
    bot.username = username;
    bot.password = password;
    bot.runtime = std::make_shared<BotRuntime>();
    bot.runtime->accountName = bot.name;
    bot.runtime->macAddr = kDefaultMac;
    bot.runtime->gidVal = kDefaultRid;
    bot.runtime->ridVal = kDefaultRid;
    bots_.push_back(std::move(bot));
}

void MultiBotManager::SetBotConfig(size_t index, const std::string& name, const std::string& loginMode,
                                   const std::string& token, const std::string& username,
                                   const std::string& password, const std::string& targetWorld) {
    if (index >= bots_.size()) return;
    auto& bot = bots_[index];
    if (bot.runtime && bot.runtime->running.load()) return;
    bot.name = name;
    bot.loginMode = loginMode;
    bot.token = token;
    bot.username = username;
    bot.password = password;
    bot.targetWorld = NormalizeWorldName(targetWorld);
    if (bot.targetWorld.empty()) bot.targetWorld = "EXIT";
    if (bot.runtime) bot.runtime->accountName = bot.name;
}

void MultiBotManager::SetBotAutomation(size_t index, const BotAutomationConfig& config) {
    if (index >= bots_.size()) return;
    bots_[index].automation = config;
    if (bots_[index].runtime) {
        std::lock_guard<std::mutex> lock(bots_[index].runtime->mu);
        bots_[index].runtime->automation = config;
    }
}

void MultiBotManager::SetBotLuaScript(size_t index, const std::string& script) {
    if (index >= bots_.size()) return;
    bots_[index].luaScript = script;
}

void MultiBotManager::SyncDisplayNames() {
    for (auto& bot : bots_) {
        if (!bot.runtime) continue;
        std::string gid;
        {
            std::lock_guard<std::mutex> lock(bot.runtime->mu);
            gid = bot.runtime->growId;
        }
        if (!gid.empty() && bot.name != gid) bot.name = gid;
    }
}

void MultiBotManager::MoveBot(size_t index, int dx, int dy) {
    if (index >= bots_.size()) return;
    auto& bot = bots_[index];
    if (!bot.runtime) return;
    bot.runtime->RequestMove(dx, dy);
}

void MultiBotManager::InteractBot(size_t index) {
    if (index >= bots_.size()) return;
    auto& bot = bots_[index];
    if (!bot.runtime) return;
    bot.runtime->RequestInteract();
}

void MultiBotManager::StopBotLua(size_t index) {
    if (index >= bots_.size()) return;
    auto& bot = bots_[index];
    if (bot.runtime) {
        bot.runtime->luaStopRequested.store(true);
        bot.runtime->luaRunning.store(false);
    }
    if (bot.luaCancel) bot.luaCancel->store(true);
    RetireThread(std::move(bot.luaThread), std::move(bot.luaDone));
    bot.luaThread.reset();
    bot.luaDone.reset();
    bot.luaCancel.reset();
}

bool MultiBotManager::RunBotLua(size_t index, const std::string& script) {
    if (index >= bots_.size()) return false;
    auto& bot = bots_[index];
    if (!bot.runtime) bot.runtime = std::make_shared<BotRuntime>();
    auto rt = bot.runtime;
    if (bot.luaCancel) bot.luaCancel->store(true);
    rt->luaStopRequested.store(true);
    auto oldThread = std::move(bot.luaThread);
    auto oldDone = std::move(bot.luaDone);
    bot.luaThread.reset();
    bot.luaDone.reset();
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    bot.luaCancel = cancel;
    auto done = std::make_shared<std::atomic<bool>>(false);
    bot.luaDone = done;
    bot.luaThread = std::make_shared<std::thread>([rt, script, oldThread, oldDone, cancel, done]() {
        if (oldThread && oldThread->joinable()) {
            try { oldThread->join(); } catch (...) {}
        }
        if (!cancel->load() && !rt->stopRequested.load()) {
            rt->luaStopRequested.store(false);
            rt->luaRunning.store(true);
            {
                std::lock_guard<std::mutex> lock(rt->mu);
                rt->luaStatus = "Running";
            }
            RunBotLuaScript(rt, script);
        } else {
            rt->luaRunning.store(false);
            std::lock_guard<std::mutex> lock(rt->mu);
            if (rt->luaStatus == "Running") rt->luaStatus = "Stopped";
        }
        done->store(true);
    });
    return true;
}

void MultiBotManager::StartBot(size_t index) {
    if (index >= bots_.size()) return;
    auto& bot = bots_[index];
    if (bot.runtime) {
        bot.runtime->stopRequested.store(true);
        bot.runtime->luaStopRequested.store(true);
    }
    if (bot.luaCancel) bot.luaCancel->store(true);
    RetireThread(std::move(bot.luaThread), std::move(bot.luaDone));
    bot.luaThread.reset();
    bot.luaDone.reset();
    bot.luaCancel.reset();
    RetireThread(std::move(bot.thread), std::move(bot.threadDone));
    bot.thread.reset();
    bot.threadDone.reset();

    std::string prevMac = kDefaultMac;
    std::string prevGid = kDefaultRid;
    std::string prevRid = kDefaultRid;
    if (bot.runtime) {
        std::lock_guard<std::mutex> lk(bot.runtime->mu);
        if (!bot.runtime->macAddr.empty()) prevMac = bot.runtime->macAddr;
        if (!bot.runtime->gidVal.empty()) prevGid = bot.runtime->gidVal;
        if (!bot.runtime->ridVal.empty()) prevRid = bot.runtime->ridVal;
    }

    bot.runtime = std::make_shared<BotRuntime>();
    bot.runtime->accountName = bot.name;
    bot.runtime->automation = bot.automation;
    bot.runtime->macAddr = prevMac;
    bot.runtime->gidVal = prevGid;
    bot.runtime->ridVal = prevRid;
    bot.runtime->targetWorld = NormalizeWorldName(bot.targetWorld);
    if (bot.runtime->targetWorld.empty()) bot.runtime->targetWorld = "EXIT";
    bot.runtime->SetStatus("Starting...");
    bot.runtime->running.store(true);

    BotConfig cfg;
    cfg.id = bot.id;
    cfg.name = bot.name;
    cfg.loginMode = bot.loginMode;
    cfg.token = bot.token;
    cfg.username = bot.username;
    cfg.password = bot.password;
    cfg.targetWorld = bot.runtime->targetWorld;
    cfg.runtime = bot.runtime;
    auto done = std::make_shared<std::atomic<bool>>(false);
    bot.threadDone = done;
    bot.thread = std::make_shared<std::thread>([cfg, done]() {
        RunBotSession(cfg);
        done->store(true);
    });
}

void MultiBotManager::StopBot(size_t index) {
    if (index >= bots_.size()) return;
    auto& bot = bots_[index];
    if (bot.runtime) {
        bot.runtime->stopRequested.store(true);
        bot.runtime->luaStopRequested.store(true);
    }
    if (bot.luaCancel) bot.luaCancel->store(true);
    RetireThread(std::move(bot.luaThread), std::move(bot.luaDone));
    bot.luaThread.reset();
    bot.luaDone.reset();
    bot.luaCancel.reset();
    RetireThread(std::move(bot.thread), std::move(bot.threadDone));
    bot.thread.reset();
    bot.threadDone.reset();
    if (bot.runtime) {
        bot.runtime->stopRequested.store(true);
        bot.runtime->luaRunning.store(false);
        bot.runtime->running.store(false);
        bot.runtime->SetStatus("Stopped");
    }
}

void MultiBotManager::RemoveBot(size_t index) {
    if (index >= bots_.size()) return;
    StopBot(index);
    bots_.erase(bots_.begin() + static_cast<std::ptrdiff_t>(index));
    if (selectedBotIndex_ == static_cast<int>(index)) selectedBotIndex_ = -1;
    else if (selectedBotIndex_ > static_cast<int>(index)) --selectedBotIndex_;
}

void MultiBotManager::StopAll() {
    for (size_t i = 0; i < bots_.size(); ++i) StopBot(i);
}

void MultiBotManager::WarpBot(size_t index, const std::string& targetWorld) {
    std::string raw = Trim(targetWorld);
    std::string target;
    std::size_t bar = raw.find('|');
    if (bar != std::string::npos) {
        std::string world = NormalizeWorldName(raw.substr(0, bar));
        std::string id = Trim(raw.substr(bar + 1));
        target = world.empty() ? std::string() : (id.empty() ? world : (world + "|" + id));
    } else {
        target = NormalizeWorldName(raw);
    }
    if (index >= bots_.size() || target.empty()) return;
    auto& bot = bots_[index];
    bot.targetWorld = target;
    if (bot.runtime) {
        bot.runtime->RequestWarp(target, true);
        if (bot.runtime->running.load()) {
            bot.runtime->SetStatus("Warping to " + target + "...");
            bot.runtime->Log("Warp requested: " + target);
        }
    }
}

void MultiBotManager::LeaveBot(size_t index) {
    if (index >= bots_.size()) return;
    auto& bot = bots_[index];
    if (!bot.runtime) return;
    auto rt = bot.runtime;
    bool inWorld = false;
    {
        std::lock_guard<std::mutex> lk(rt->mu);
        inWorld = rt->inWorld;
        rt->targetWorld = "EXIT";
    }
    bot.targetWorld = "EXIT";
    rt->warpPending.store(false);
    rt->manualWarp.store(false);
    if (!rt->running.load() || !inWorld) {
        rt->Log("Leave requested (not in world)");
        return;
    }
    rt->QueueText(3, "action|quit_to_exit\n");
    rt->SetStatus("Leaving world...");
    rt->Log("Leave: quit_to_exit");
}

void MultiBotManager::StartClipboardListener() {
    listenerRunning_.store(true);
}

void MultiBotManager::StopClipboardListener() {
    listenerRunning_.store(false);
    if (listenerThread_ && listenerThread_->joinable()) listenerThread_->join();
    listenerThread_.reset();
}

void MultiBotManager::PollClipboard() {
    std::vector<std::string> pending;
    {
        std::lock_guard<std::mutex> lock(clipboardMu_);
        pending.swap(clipboardPending_);
    }
    for (const auto& candidate : pending) {
        std::string err;
        if (!ParseTokenInput(candidate, err)) continue;
        bool exists = false;
        for (const auto& bot : bots_) {
            if (bot.token == candidate) {
                exists = true;
                break;
            }
        }
        if (!exists) AddBot("", candidate);
    }
}

}  // namespace di::multibot


