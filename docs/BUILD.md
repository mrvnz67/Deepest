# Build & Installation

## 1. Requirements

| Component | Version / Location |
|---|---|
| Android SDK Platform | **36** |
| Android Build Tools | **36.1.0** |
| Android NDK | **27.0.12077973** |
| CMake | **3.22.1** |
| Gradle | **8.13** |
| Android Gradle Plugin | **8.13.2** |
| JDK for Gradle | JDK 21 (Android Studio JBR) |
| Java compile target | 17 |
| Min SDK | 26 (Android 8.0) |
| Target SDK | 35 |
| ABI | `arm64-v8a`, `x86_64` |
| C++ compiler | C++20, flags `-O2 -fexceptions -frtti` |

> **Important:** use Gradle 8.13. Gradle 9.x is incompatible with AGP 8.13.2 and fails with `InternalProblems ... removed in Gradle 9.6.0`.

This repository does not include a Gradle Wrapper (`gradlew`). Use Gradle 8.13 installed on your machine or CI.

## 2. Project Configuration

- `applicationId` / namespace: `com.deepest.app`
- `versionCode`: 1
- `versionName`: `1.0`
- `compileSdk`: 36
- `buildToolsVersion`: `36.1.0`
- `minSdk`: 26
- `targetSdk`: 35
- `ndkVersion`: `27.0.12077973`
- No external Gradle dependencies for the base app; the UI uses `android.*`. The optional Discord SDK adds AndroidX `core`/`browser` only when its AAR is present.
- Native library: `libdeepest.so` from `app/src/main/cpp/CMakeLists.txt`.
- Vendored libraries:
  - `third_party/enet` — ENet from `https://github.com/northXD`
  - `third_party/lua54` — Lua 5.4 from `lua.org`

`gradle.properties` pins `org.gradle.java.home` to Android Studio JBR (JDK 21).

### Optional Discord Rich Presence

Discord Rich Presence uses the proprietary **Discord Social SDK**, which is not committed to this repo. Without it the app still builds and runs; presence stays inert.

1. Enable `Discord Social SDK` for application `1586342611034316901` in the [Discord Developer Portal](https://discord.com/developers/applications).
2. Download the Android/C++ SDK and copy `discord_partner_sdk.aar` to `app/libs/discord_partner_sdk.aar` (gitignored).
3. Rebuild. If the native cache already exists, run a clean build first.

The application ID defaults to `1586342611034316901`; override it with `-Pdiscord.application.id=...` or `discord.application.id=...` in `local.properties`. When the AAR is present, the APK includes `libdiscord_partner_sdk.so`; otherwise only the no-op bridge is built. Diagnose with `adb logcat -s DiscordPresence`. Rich Presence requires the Discord Android app installed and signed in on the device.

## 3. Debug Build

### Windows PowerShell

Run from the project root `D:\Deepest`:

```powershell
& 'C:\Users\HYPE AMD\.gradle\wrapper\dists\gradle-8.13-bin\5xuhj0ry160q40clulazy9h7d\gradle-8.13\bin\gradle.bat' :app:assembleDebug --console=plain
```

If `gradle` 8.13 is on your `PATH`:

```powershell
gradle :app:assembleDebug --console=plain
```

### Output

```text
app/build/outputs/apk/debug/app-debug.apk
```

The first build compiles native C++ for `arm64-v8a` and `x86_64`; later builds reuse the cache in `app/.cxx`.

## 4. Clean Build

If you hit strange errors after changing CMake or native sources:

```powershell
& 'C:\Users\HYPE AMD\.gradle\wrapper\dists\gradle-8.13-bin\5xuhj0ry160q40clulazy9h7d\gradle-8.13\bin\gradle.bat' clean :app:assembleDebug --console=plain
```

Or remove the native cache:

```powershell
Remove-Item -Recurse -Force app\.cxx, app\build\intermediates\cxx -ErrorAction SilentlyContinue
```

## 5. Install on a Device

Enable USB debugging, connect a device/emulator, then:

```powershell
& 'C:\Users\HYPE AMD\AppData\Local\Android\Sdk\platform-tools\adb.exe' install -r 'app\build\outputs\apk\debug\app-debug.apk'
```

Check connected devices:

```powershell
adb devices
```

The debug APK contains the `arm64-v8a` ABI (most modern phones) and `x86_64` (emulator). Devices with another ABI cannot install it; add the ABI in `app/build.gradle` and rebuild.

## 6. Logging and Debugging

Native logs use the `Deepest` tag:

```powershell
adb logcat -s Deepest
```

Per-account bot logs are available in the app:

- **Bots → Logs** — bot activity log.
- **Bots → Debug** — verbose debug log (depends on `debugMask`).
- Snapshot mirror file: `<filesDir>/live_snapshot.json` (usually `/data/data/com.deepest.app/files/live_snapshot.json`).

To read files from a debug build:

```powershell
adb shell run-as com.deepest.app cat files/bot.json
adb shell run-as com.deepest.app cat files/live_snapshot.json
```

## 7. Verification

This project has no unit tests yet. Verify changes by:

1. A successful `:app:assembleDebug` (Java + native compiled).
2. Installing the APK on a device/emulator.
3. Launching the app and confirming it does not crash on startup.
4. Testing the changed flow (login, packets, automation, Lua, UI).

## 8. Adding Native Files

Every new `.cpp`/`.c` file under `app/src/main/cpp` must be added to the `add_library(deepest SHARED ...)` source list in `CMakeLists.txt`, otherwise linking fails with missing symbols.

After changing `CMakeLists.txt`, do a clean build so the CMake configuration is regenerated.

## 9. Release Build (Note)

The project is currently configured for debug. For release distribution, add `signingConfigs` and `buildTypes.release` in `app/build.gradle`; otherwise the release APK is unsigned and cannot be installed directly.

## 10. Build Troubleshooting

| Symptom | Likely cause | Solution |
|---|---|---|
| `InternalProblems ... Gradle 9.6.0` | Gradle is too new | Use Gradle 8.13 |
| `NDK not found` / `CMake not found` | SDK components are not installed | Install NDK `27.0.12077973` and CMake `3.22.1` via SDK Manager |
| `undefined reference` at link time | New `.cpp` file is not in `CMakeLists.txt` | Add it to `add_library`, then clean build |
| `Execution failed for task ':app:compileDebugJavaWithJavac'` | Wrong JDK | Make sure `org.gradle.java.home` points to JBR JDK 21 |
| APK cannot be installed (`INSTALL_FAILED_NO_MATCHING_ABIS`) | Unsupported device ABI | Use an `arm64-v8a` device / `x86_64` emulator, or add the ABI |
| Native error at runtime | Game protocol changed / invalid token | Check `adb logcat -s Deepest`, then update constants in `gt_protocol.hpp` / `gt_login.cpp` |

Runtime issues (login, connection, Lua): [TROUBLESHOOTING.md](TROUBLESHOOTING.md)
