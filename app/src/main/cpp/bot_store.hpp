#pragma once
#include <string>

namespace di::multibot {
bool StoreSaveBots(std::string* errOut);
int StoreLoadBots(std::string* errOut);
}
