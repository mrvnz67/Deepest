#pragma once
#include <cstdint>
#include <memory>
#include <string>

#include "multibot_manager.hpp"

namespace di::multibot {

struct BotConfig {
    std::uint64_t id = 0;
    std::string name;
    std::string loginMode;
    std::string token;
    std::string username;
    std::string password;
    std::string targetWorld;
    std::string proxy;
    std::string mac;
    std::string rid;
    std::string platform;
    bool bypassLogon = false;
    std::shared_ptr<BotRuntime> runtime;
};

void RunBotSession(const BotConfig& config);
void RunBotLuaScript(std::shared_ptr<BotRuntime> runtime, std::string source);

}  // namespace di::multibot
