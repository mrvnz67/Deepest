# Troubleshooting

A guide to common issues with building, installing, logging in, connecting, automation, and Lua.

## 1. Build

| Symptom | Cause | Solution |
|---|---|---|
| `InternalProblems ... removed in Gradle 9.6.0` | Gradle 9.x | Use Gradle 8.13 |
| `SDK location not found` | `ANDROID_HOME` / `local.properties` missing | Set `ANDROID_HOME` or create `local.properties` with `sdk.dir=...` |
| `NDK not found` / `CMake not found` | SDK components not installed | Install NDK `27.0.12077973` and CMake `3.22.1` via SDK Manager |
| `undefined reference` at link time | New `.cpp` file not in `CMakeLists.txt` | Add it to `add_library(deepest SHARED ...)`, then clean build |
| `compileDebugJavaWithJavac` fails | Wrong JDK | `gradle.properties` must point to JBR JDK 21 |
| CMake changes not picked up | Stale `.cxx` cache | Delete `app/.cxx` and `app/build/intermediates/cxx`, then rebuild |
| Slow build / OOM | Building two ABIs at once | Close other processes; temporarily build a single ABI if needed |

Clean + build command:

```powershell
& 'C:\Users\HYPE AMD\.gradle\wrapper\dists\gradle-8.13-bin\5xuhj0ry160q40clulazy9h7d\gradle-8.13\bin\gradle.bat' clean :app:assembleDebug --console=plain
```

## 2. Installation

| Symptom | Cause | Solution |
|---|---|---|
| `no devices/emulators found` | Device not detected | Check `adb devices`, allow USB debugging |
| `INSTALL_FAILED_NO_MATCHING_ABIS` | Device ABI not included in APK | The APK supports `arm64-v8a` and `x86_64`; use a matching device/emulator |
| `INSTALL_FAILED_UPDATE_INCOMPATIBLE` | Signature differs from installed version | Uninstall the old version (`adb uninstall com.deepest.app`) and reinstall |
| `INSTALL_FAILED_USER_RESTRICTED` | Install permission blocked | Enable "Install via USB" / disable verification |

## 3. Login

| Symptom | Cause | Solution |
|---|---|---|
| Status `Login rejected` | Wrong or expired token/credentials | Get a fresh token; check GrowID username/password |
| Google login does not produce a token | Final URL/text is incomplete | Copy the final URL after login or the entire final page text |
| Login stuck at server discovery | Network issue / server changed | Check internet, proxy, and `adb logcat -s Deepest` |
| All bots fail after a game update | Protocol constants changed | Check `kGameVersion`, `kProtocol`, `kFHash` in `gt_protocol.hpp` and the login flow in `gt_login.cpp` |
| `SetBotConfig` has no effect | Bot is running | Stop the bot, edit, then start it again |

## 4. Connection & Session

| Symptom | Cause | Solution |
|---|---|---|
| Bot disconnects repeatedly | Auto-reconnect is on but login/protocol fails | Check the bot log; distinguish login errors from connection errors |
| Bot does not reconnect | `autoReconnect = false` or bot was stopped | Enable auto-reconnect, restart the bot |
| Bot leaves when a moderator appears | `autoDisconnect` + `autoDisconnectWhenMods` | That is intended behavior; disable it if not needed |
| Session dies with the screen off | Battery optimization | Allow notifications, disable battery optimization for the app, keep the foreground service running |
| Warp/move does not work | World not ready or position unknown | Wait for `inWorld`, check `hasPos` and pathfinding |

## 5. Automation

| Symptom | Cause | Solution |
|---|---|---|
| UI changes are not saved | Bot is running / patch failed | Stop the bot; check `bot.json` and logs |
| Rotation stops | Seed/block ID mismatch | Set `rotationSeedId`; the UI adjusts `rotationBlockId = seedId - 1` |
| Move is inactive | Rotation or BF ID is active | Disable the other module |
| Auto collect does not pick up | Radius too small / drop not registered yet | Increase `collectRadius`, inspect `getObjects()` via Lua |
| Spam does not send | Empty text or long delay | Fill at least `spamText1`, lower `spamDelayMs` |
| Lua `getNpc` is empty | NPC packet handler is incomplete | Known limitation; not a configuration bug |

## 6. Lua Executor

| Symptom | Cause | Solution |
|---|---|---|
| Script errors and stops | Syntax/runtime error | Check the Logs tab for `Lua error: ...` |
| Script will not stop | Loop without `sleep` / `stopBotLua` not called | Call stop; ensure loops use `sleep` so the hook can run |
| Callback never fires | Wrong event name | Use official events: `OnPacket`, `OnVarlist`, `OnJoinWorld`, `OnUpdate`, `OnRawPacket`, `OnIncomingRawPacket` |
| HTTP fails | Invalid URL / proxy / network | Check whether `makeRequest` returns `nil`, check the global proxy |
| `getTile` returns 0 | World not parsed yet or coordinates out of bounds | Wait for world join; check `tile_x`, `tile_y` |
| `addCallback` does not run | Events need pumping | Call `sleep` in the main script loop so `BotLuaPump` runs |

## 7. Item DB & UI

| Symptom | Cause | Solution |
|---|---|---|
| Item search is empty | `items.dat` not copied yet | Restart the app; the file is copied to `<filesDir>/items.dat` on startup |
| Snapshot empty / UI not updating | Invalid JSON | Check `live_snapshot.json`; make sure string escaping is correct |
| App crashes when opening a tab | Null/index bug in `refresh()` | Check `adb logcat`; fix the guard in the relevant screen |

## 8. Debugging Tools

```powershell
# Native log
adb logcat -s Deepest

# View bot.json
adb shell run-as com.deepest.app cat files/bot.json

# View the latest snapshot
adb shell run-as com.deepest.app cat files/live_snapshot.json
```

In the app:

- **Bots → Logs** — per-bot activity log.
- **Bots → Debug** — verbose debug log; enable via `debugMask`.
- **Lua Executor** — `log()` for quick output.
- **Executor + getExtraTile/getObjects/getPlayers** — inspect world state.

## 9. Before Reporting a Bug

Include:

1. Reproduction steps.
2. APK version (`versionName`) and device/Android version.
3. Whether the build succeeded (Gradle error message if not).
4. A snippet of `adb logcat -s Deepest` or the bot log.
5. Whether the issue affects one bot or all bots.
