// Real Discord Rich Presence bridge over the Discord Social SDK.
// Compiled only when discord_partner_sdk.aar is present (see CMakeLists.txt).

#include <android/log.h>
#include <jni.h>

#include <exception>
#include <memory>
#include <mutex>
#include <string>

#define DISCORDPP_IMPLEMENTATION
#include "discordpp.h"

namespace {

std::unique_ptr<discordpp::Client> g_client;
std::mutex g_clientMutex;

std::string toStdString(JNIEnv* env, jbyteArray value) {
    if (value == nullptr) return {};
    const jsize length = env->GetArrayLength(value);
    std::string result(static_cast<std::size_t>(length), '\0');
    if (length > 0) {
        env->GetByteArrayRegion(value, 0, length, reinterpret_cast<jbyte*>(result.data()));
    }
    return result;
}

void releaseClientLocked() {
    if (!g_client) return;
    try {
        g_client->ClearRichPresence();
    } catch (...) {
        // Tearing down anyway.
    }
    g_client.reset();
}

}  // namespace

extern "C" {

JNIEXPORT jboolean JNICALL
Java_com_deepest_app_DiscordPresence_nativeInitialize(JNIEnv*, jclass, jlong applicationId) {
    __android_log_print(ANDROID_LOG_INFO, "DiscordPresence", "nativeInitialize id=%lld", static_cast<long long>(applicationId));
    if (applicationId <= 0) return JNI_FALSE;
    std::lock_guard<std::mutex> lock(g_clientMutex);
    try {
        releaseClientLocked();
        g_client = std::make_unique<discordpp::Client>();
        if (!*g_client) {
            __android_log_print(ANDROID_LOG_WARN, "DiscordPresence", "Client invalid after construction");
            g_client.reset();
            return JNI_FALSE;
        }
        g_client->SetApplicationId(static_cast<uint64_t>(applicationId));
        __android_log_print(ANDROID_LOG_INFO, "DiscordPresence", "nativeInitialize ok");
        return JNI_TRUE;
    } catch (const std::exception& e) {
        __android_log_print(ANDROID_LOG_WARN, "DiscordPresence", "nativeInitialize exception: %s", e.what());
        g_client.reset();
        return JNI_FALSE;
    } catch (...) {
        __android_log_print(ANDROID_LOG_WARN, "DiscordPresence", "nativeInitialize unknown exception");
        g_client.reset();
        return JNI_FALSE;
    }
}

JNIEXPORT jboolean JNICALL
Java_com_deepest_app_DiscordPresence_nativeUpdateActivity(
    JNIEnv* env, jclass, jbyteArray details, jbyteArray state) {
    const std::string detailsValue = toStdString(env, details);
    const std::string stateValue = toStdString(env, state);

    std::lock_guard<std::mutex> lock(g_clientMutex);
    if (!g_client) {
        __android_log_print(ANDROID_LOG_WARN, "DiscordPresence", "update skipped: no client");
        return JNI_FALSE;
    }
    try {
        discordpp::Activity activity;
        activity.SetType(discordpp::ActivityTypes::Playing);
        activity.SetName("Deepest");
        if (detailsValue.size() >= 2) activity.SetDetails(detailsValue);
        if (stateValue.size() >= 2) activity.SetState(stateValue);
        discordpp::ActivityButton joinButton;
        joinButton.SetLabel("Join Here");
        joinButton.SetUrl("https://github.com/mrvnz67/Deepest");
        activity.AddButton(std::move(joinButton));
        g_client->UpdateRichPresence(
            std::move(activity), [](const discordpp::ClientResult& result) {
                if (!result.Successful()) {
                    __android_log_print(ANDROID_LOG_WARN, "DiscordPresence",
                                        "Rich presence update failed: %s", result.Error().c_str());
                } else {
                    __android_log_print(ANDROID_LOG_INFO, "DiscordPresence",
                                        "Rich presence updated");
                }
            });
        __android_log_print(ANDROID_LOG_INFO, "DiscordPresence", "update queued");
        return JNI_TRUE;
    } catch (const std::exception& e) {
        __android_log_print(ANDROID_LOG_WARN, "DiscordPresence", "update exception: %s", e.what());
        return JNI_FALSE;
    } catch (...) {
        __android_log_print(ANDROID_LOG_WARN, "DiscordPresence", "update unknown exception");
        return JNI_FALSE;
    }
}

JNIEXPORT void JNICALL
Java_com_deepest_app_DiscordPresence_nativeRunCallbacks(JNIEnv*, jclass) {
    std::lock_guard<std::mutex> lock(g_clientMutex);
    try {
        discordpp::RunCallbacks();
    } catch (const std::exception& e) {
        __android_log_print(ANDROID_LOG_WARN, "DiscordPresence", "RunCallbacks exception: %s", e.what());
    } catch (...) {
        __android_log_print(ANDROID_LOG_WARN, "DiscordPresence", "RunCallbacks unknown exception");
    }
}

JNIEXPORT void JNICALL
Java_com_deepest_app_DiscordPresence_nativeShutdown(JNIEnv*, jclass) {
    std::lock_guard<std::mutex> lock(g_clientMutex);
    releaseClientLocked();
}

}  // extern "C"
