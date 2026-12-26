#pragma once

#include <string>

namespace di::multibot {

struct GoogleLoginLink {
    std::string url;
    std::string rid;
    std::string wk;
    std::string mac;
    std::string error;
};

struct GoogleBrowserSnapshot {
    bool open = false;
    bool done = false;
    std::string status;
    std::string url;
    std::string token;
    std::string error;
};

GoogleLoginLink GenerateGoogleLoginLink();
void StartGoogleLoginBrowser(const std::string& url, const std::string& rid, const std::string& wk);
void StopGoogleLoginBrowser();
GoogleBrowserSnapshot GetGoogleBrowserSnapshot();
bool ConsumeGoogleLoginToken(std::string& token, std::string& error);

}  // namespace di::multibot
