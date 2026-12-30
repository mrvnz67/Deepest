#pragma once
#include <atomic>
#include <functional>
#include <optional>
#include <string>

#include "gt_http.hpp"

namespace di::multibot {

using LogFn = std::function<void(const std::string&)>;

struct ServerData {
    std::string server;
    std::string port;
    std::string loginUrl;
    std::string meta;
    int serverType = 0;
    std::string raw;

    bool Valid() const { return !server.empty() && !port.empty() && !loginUrl.empty() && !meta.empty(); }
};

struct ParsedToken {
    std::string token;
    std::string rid;
    std::string mac;
    std::string wk;
    std::string hash;
    std::string platformId;
    std::string name;
    std::string cbits;
    std::string playerAge;
    std::string vid;
    std::string localId;
    bool googleRefresh = true;
    bool directLtoken = false;
};

struct LoginIdentity {
    std::string gameVersion;
    std::string rid;
    std::string mac;
    std::string wk;
    std::string hash;
    std::string hash2;
    std::string fz;
    std::string zf;
    std::string cbits;
    std::string playerAge;
    std::string gdpr;
    std::string country;
    std::string category;
    std::string totalPlaytime = "0";
    std::string klv;
    std::string platformId;
    std::string tankIdName;
    std::string vid;
    std::string steamToken;
};

enum class LoginMode { GrowId, Google };

struct LoginInput {
    LoginMode mode = LoginMode::GrowId;
    std::string username;
    std::string password;
    std::string token;
    bool bypassLtokenCheck = false;
};

struct LoginResult {
    bool ok = false;
    LoginMode mode = LoginMode::GrowId;
    bool provider = false;
    bool oauthFlow = false;
    bool directLtoken = false;
    ServerData server;
    LoginIdentity identity;
    std::string sessionToken;
    std::string error;
};

std::string ProviderProtocol();
std::string DefaultKlv(const std::string& rid, const std::string& hash);
std::string NormalizeWorldName(const std::string& input);

bool FetchServerData(HttpClient& client, ServerData& out, std::string& err,
                     const std::atomic<bool>* stop = nullptr);
std::optional<ParsedToken> ParseTokenInput(const std::string& input, std::string& err);
LoginIdentity MakeDefaultIdentity();
LoginIdentity MakeGoogleIdentity(const ParsedToken& token, bool provider);
std::string BuildChecktokenClientData(const LoginIdentity& id, const std::string& meta, bool oauth);
std::string BuildGatewayPacket(const LoginResult& login);
std::string BuildRedirectPacket(const LoginResult& login, const std::string& token,
                                const std::string& user, const std::string& doorId,
                                const std::string& uuid, const std::string& lmode,
                                const std::string& tankIdName);
bool GoogleCheckToken(HttpClient& client, const std::string& refreshToken, const std::string& clientData,
                      std::string& outLtoken, std::string& err, const std::atomic<bool>* stop = nullptr);
bool DashboardLinks(HttpClient& client, const ServerData& server, std::string& growUrl, std::string& googleUrl,
                    std::string& err, const std::atomic<bool>* stop = nullptr);
bool GrowIdLogin(HttpClient& client, const std::string& username, const std::string& password,
                 const ServerData& server, std::string& outToken, std::string& err,
                 const std::atomic<bool>* stop = nullptr);
bool LoginAndFetchToken(HttpClient& client, const LoginInput& input, LoginResult& out, const LogFn& log,
                        const std::atomic<bool>* stop = nullptr);
std::string GenerateGoogleRedirectUrl(std::string& outError);
std::string FetchGoogleValidate(const std::string& url, const std::string& rid, const std::string& wk);

}  // namespace di::multibot
