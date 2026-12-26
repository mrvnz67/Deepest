// No-op Discord presence bridge, built when the proprietary Discord Social SDK
// is absent. Exports the same JNI symbols as discord_presence.cpp.

#include <jni.h>

extern "C" {

JNIEXPORT jboolean JNICALL
Java_com_deepest_app_DiscordPresence_nativeInitialize(JNIEnv*, jclass, jlong) {
    return JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_com_deepest_app_DiscordPresence_nativeUpdateActivity(
    JNIEnv*, jclass, jbyteArray, jbyteArray) {
    return JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_deepest_app_DiscordPresence_nativeRunCallbacks(JNIEnv*, jclass) {}

JNIEXPORT void JNICALL
Java_com_deepest_app_DiscordPresence_nativeShutdown(JNIEnv*, jclass) {}

}  // extern "C"
