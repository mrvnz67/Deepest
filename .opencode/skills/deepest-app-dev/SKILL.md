---
name: deepest-app-dev
description: Develops and extends the Deepest Android multibot app (Java UI + C++20 JNI engine, ENet Growtopia protocol, Lua executor, automation, snapshot bridge). Use when modifying files under D:\Deepest: app/src/main/java/com/deepest/app, app/src/main/cpp, NativeBridge/JNI, bot_engine, Lua API, AutomationConfig/AutomationScreen, snapshot JSON, bot_store, gradle build, or debugging bot sessions.
---

# Deepest App Development

Deepest is an Android multi-account game bot client (`com.deepest.app`). The UI is pure Java
(programmatic views, no AndroidX, no third-party Gradle dependencies) and all bot/network logic
lives in a C++20 shared library (`libdeepest.so`) loaded via JNI.

## Orientation (read before editing)

```
app/src/main/java/com/deepest/app/
  MainActivity.java      single Activity, top tabs, 400ms ticker, clipboard/Google login flow
  Snapshot.java          parses native snapshot JSON -> bots list
  AutomationConfig.java  Java mirror of native BotAutomationConfig (toJson/fromJson)
  NativeBridge.java      native method declarations (must match jni_bridge.cpp)
  Ui.java                static UI factory/theme helpers (dp/sp, colors, buttons, cards...)
  *Screen.java           TabScreen implementations: Bots, Dashboard, Proxy, Automation, Lua, ItemsDb
  ProfileScreen/InventoryScreen/LogsScreen/DebugScreen/WorldView  Bots sub-tabs
  BotAddDialog.java      add bot (Google Token / GrowID / Custom)
  BotService.java        foreground service (wake/wifi locks, notification, overlay window)
  HttpBridge.java        Java HTTP implementation called from native via JNI
  Snapshot.java          UI-side model of native state

app/src/main/cpp/
  CMakeLists.txt         sources list for libdeepest (add new .cpp here!)
  multibot_manager.hpp   BotRuntime, BotAccount, BotAutomationConfig, MultiBotManager, queues
  multibot_manager.cpp   runtime helpers, CRUD, Start/Stop, Lua thread launch, reaper
  bot_engine.cpp         ~5300 lines: ENet client, login/redirect loop, packet handling,
                         automation ticks, full Lua API + registration + script runner
  bot_engine.hpp         BotConfig + RunBotSession / RunBotLuaScript
  gt_protocol.*          game wire protocol: constants, GameUpdatePacket, VariantList, packet makers
  gt_login.*             server discovery, token parsing, GrowID/Google login, gateway/redirect packets
  gt_http.*              cookie-aware HttpClient; native HTTP must go through this
  jni_util.*             JNI string conversion + HttpRequest -> Java HttpBridge
  jni_bridge.cpp         JNI entry points, Automation<->JSON, BuildSnapshot
  itemdb.*               items.dat parser + item search/metadata
  bot_store.cpp          saves/loads <filesDir>/bot.json (flat JSON)
  native_compat.cpp      paths, screen size, clock, proxy, Android log wrapper
  mini_json.hpp          JsonEscapeStr, ParseFlatJsonObject, JsonBool/Int/Str
  compat.hpp             Android shims (GetTickCount64, env vars, fopen_s, ...)
  third_party/enet, third_party/lua54  vendored libraries (avoid editing)
```

## Build & verify

There is **no gradle wrapper**. Use Gradle **8.13** (AGP 8.13.2 fails on Gradle 9.x with
`InternalProblems ... removed in Gradle 9.6.0`). On this machine:

```powershell
& 'C:\Users\HYPE AMD\.gradle\wrapper\dists\gradle-8.13-bin\5xuhj0ry160q40clulazy9h7d\gradle-8.13\bin\gradle.bat' :app:assembleDebug --console=plain
```

- Output APK: `app/build/outputs/apk/debug/app-debug.apk`
- `gradle.properties` pins `org.gradle.java.home` to Android Studio JBR (JDK 21); Java
  compile target is 17. NDK `27.0.12077973`, CMake 3.22.1, ABIs `arm64-v8a` + `x86_64`.
- There are no unit tests. Verification = native + Java compile via `:app:assembleDebug`
  (a full native rebuild is quick; the prebuilt `.cxx` cache lives in `app/.cxx`).
- Optional device check: `C:\Users\HYPE AMD\AppData\Local\Android\Sdk\platform-tools\adb.exe`
  -> `adb install -r app\build\outputs\apk\debug\app-debug.apk`, `adb logcat -s Deepest`.
- Adding a new `.cpp`/`.c` under `app/src/main/cpp` also requires adding it to
  `add_library(deepest SHARED ...)` in `CMakeLists.txt`.

## Runtime architecture

- **UI thread**: `MainActivity` ticker every 400 ms -> `Snapshot.load()` ->
  `NativeBridge.snapshot()` -> C++ `BuildSnapshot()` (jni_bridge.cpp:171) -> parses JSON ->
  `currentScreen.refresh()`. Each `TabScreen` (`build()` once + `refresh()` every tick) must
  keep `refresh()` cheap and rebuild only when a signature/key changes (`rowsSig`, `builtKey`).
- **Bot thread** (one per running bot): `MultiBotManager::StartBot` -> `RunBotSession`
  (bot_engine.cpp:2639) -> `LoginAndFetchToken` loop -> `RunConnectedChain` (bot_engine.cpp:564)
  which connects ENet, follows redirect legs (up to 6), parses map/inventory/drops/players, and
  runs automation in the packet loop; auto-reconnects unless stopped/rejected/autoDisconnect or
  `autoReconnect == false`.
- **Lua thread** (one per bot script): `MultiBotManager::RunBotLua` -> `RunBotLuaScript`
  (bot_engine.cpp:5284). Bot thread feeds events via `BotRuntime::PushLuaEvent`
  (`Text`, `RawIncoming`, `RawOutgoing`, `Varlist`, `JoinWorld`); Lua actions are queued via
  `QueueText` / `QueueRaw` and consumed by the bot thread. `luaStopRequested` + Lua count hook
  abort scripts; `sleep` yields while pumping `BotLuaPump`.
- **Thread retirement**: never join a bot/Lua thread on the UI thread. `RetireThread` /
  `EnsureReaper` join finished threads asynchronously.
- **Shared state**: `BotAccount` = persistent config + thread handles. `BotRuntime` =
  live mutable state guarded by `mu` (plus atomics `running`, `stopRequested`, `warpPending`,
  `luaRunning`, `luaStopRequested`). Automation reads a snapshot copy `cfgCopy` under `mu`.
- **Native -> Java data** is JSON strings (snapshot, item query, google link, save/load).
  `jni_bridge.cpp` also mirrors the snapshot to `<filesDir>/live_snapshot.json` (throttled 500 ms).
- **HTTP from native** goes `gt_http.cpp` `HttpClient` -> `di::android::HttpRequest` ->
  Java `HttpBridge.request` (JNI-cached in `JNI_OnLoad`/`JniCacheClasses`). Do not open raw
  native sockets for HTTP. Proxy is global via `SetDiHttpProxy` / `SetGlobalHttpProxy`.
- **items.dat**: `MainActivity.ensureItemsAsset()` copies `assets/items.dat` (5.7 MB) to
  `filesDir/items.dat`, then `NativeBridge.init` calls `ItemDbLoad`/`ItemDbEnsure`.
- **Persistence**: `bot_store.cpp` writes/read `<filesDir>/bot.json` using flat-key JSON
  (`mini_json.hpp`), field-by-field in `StoreSaveBots`/`StoreLoadBots`.

## Key conventions & pitfalls

- **No AndroidX, no added Gradle dependencies.** Plain `android.*` widgets, programmatic UI,
  theme constants and helpers from `Ui.java` (`Ui.dp/sp`, `Ui.col/row/lp/matchWidth`,
  `Ui.card/button/input/intField/toggleRow/switchView/seekBar/chip/dialog/section/hint`).
  Screens hold per-screen static state and read `act.snap.bots`, `act.selectedBot()`.
- **Automation edits use a diff**: `AutomationScreen` edits a `draft`, calls
  `act.pushAutomationDiff(idx, baseDraft, draft)` so stale drafts never clobber fields changed
  elsewhere. Never send the whole config from the UI when only one field changed.
- **JSON safety**: always escape strings with `JsonEscapeStr`; stray invalid UTF-8 is replaced
  with `?` on purpose (see comment in `mini_json.hpp`) to avoid corrupting the snapshot.
  `BuildSnapshot` must emit valid JSON at all times; the Java side silently drops everything on
  parse failure.
- **Locking**: use `std::lock_guard<std::mutex>` on `runtime->mu` for mutable runtime fields;
  copy under lock and do slow work (sleep/network/logging) outside the lock. Check
  `runtime.stopRequested` / `luaStopRequested.load()` in all loops and sleeps (`SleepStop`,
  `BotLuaSleep`).
- **Compatibility**: don't rename/remove JSON keys, `bot.json` keys, Lua globals, or saved
  field names — existing user bots/scripts depend on them. Lua registers both camelCase and
  PascalCase aliases in `RegisterBotLua` (bot_engine.cpp:5096); keep that pattern.
- **Packets**: use `GamePacketType` enum values and `MakeTextPacket`/`MakeGamePacket`/
  `GameUpdatePacket` in `gt_protocol.*`; protocol constants (`kGameVersion "5.63"`,
  `kProtocol 229`, default identity strings) live at the top of `gt_protocol.hpp`.
- **C++ style**: `namespace di::multibot`, C++20, `-O2 -fexceptions -frtti`, header guards
  `#pragma once`, anonymous namespaces for file-local helpers, `runtime.Log(...)` for bot logs,
  `DeepestInfoLog(...)` for native logcat (`tag Deepest`).
- **Errors in UI**: `refresh()` runs every tick; guard nulls and index bounds (`idx < 0 ||
  idx >= snap.bots.size()`), never block, never call long-running native work from `refresh()`.
- `SetBotConfig` ignores changes while that bot is running. `data/icon.jpeg` is a source
  asset, not packaged. Only `app_name` lives in strings.xml; other UI strings are hardcoded
  (labels mix English/Indonesian).

## Recipes

### Add a bot automation option (the most common feature)
1. `multibot_manager.hpp`: add field(s) + default to `BotAutomationConfig`.
2. `jni_bridge.cpp`: add key to `AutomationToJson` (line 31) and `AutomationFromJson` (line 83)
   using `B(...)`, `I(...)`, `S(...)` / `JsonBool`, `JsonInt`, `JsonStr` with the same key name.
3. `bot_store.cpp`: add matching `S`/`B`/`I` in `StoreSaveBots` and matching read in
   `StoreLoadBots` (both `StoreLoadBots` locals: `gs`, `gi`, `gb`).
4. `AutomationConfig.java`: field + `fromJson` (`o.opt*`) + `toJson` (`o.put`) — `copy()` derives
   from these automatically.
5. `AutomationScreen.java`: add UI in the relevant module builder (`buildRotation`, `buildPnb`,
   `buildMove`, `buildBfId`, `buildSpam`) mutating `draft` and calling `push()`.
6. `bot_engine.cpp`: implement in the `RunConnectedChain` tick (read `cfgCopy` around
   bot_engine.cpp:2429-2618); gate on `hasPos`/world ready as appropriate, log via
   `runtime.Log`, use the existing helper lambdas (`sendGame`, `getLocalTileId`,
   `setLocalTileId`, path/route helpers, etc.).
7. Rebuild with Gradle 8.13.

### Add a Lua API function
1. Write `int BotLuaXxx(lua_State* L)` in bot_engine.cpp: get runtime with
   `BotLuaRuntime(L)`, validate with `luaL_check*`, return result count (return `false`/`0`
   when runtime is null), respect stop checks in loops.
2. Register it in `RegisterBotLua` (bot_engine.cpp:5096) with all expected aliases via
   `reg(fn, "name")`; add to `gt`/`bot` tables if the API family belongs there.
3. Outbound actions: `rt->QueueText(type, text)` / `rt->QueueRaw(bytes)` or runtime request
   flags (`RequestWarp`, `RequestMove`, `RequestInteract`, ...) consumed by the bot thread —
   never touch ENet from Lua.
4. Events are delivered through `AddCallback`/`AddHook` (`OnPacket`, `OnVarlist`, `OnRender`,
   `OnJoinWorld`, `OnUpdate`, `OnRawPacket`, `OnIncomingRawPacket`); edit `BotLuaPump` only
   when adding a new event type (also extend `BotLuaEventType` + `EmitLua*`).

### Add a JNI call / snapshot field
- JNI: declare `public static native ...` in `NativeBridge.java`, implement
  `Java_com_deepest_app_NativeBridge_<name>` in `jni_bridge.cpp`, convert strings with
  `Js(env, jstr)` / `JsOut(env, str)`. Return complex data as JSON.
- Snapshot field: add to `BuildSnapshot` (copy runtime values under `runtime->mu`, escape
  strings) -> add field + parse in `Snapshot.BotInfo` / `Snapshot.load()` -> read in screen.
- New per-bot persistent settings: `BotAccount` + `SetBotConfig`/`Add*` in
  `multibot_manager.*`, `bot_store.cpp`, `NativeBridge`, `ProfileScreen`/`BotAddDialog`.

### Add a top-level tab / screen
- Add a `TabScreen` implementation (build once, refresh per tick, use `Ui.*`), then add the
  name to `MainActivity.TAB_NAMES` and a `case` in `showTab`. Bots sub-tabs are managed in
  `BotsScreen` (`SUB_TABS`).

### Protocol / login changes
- Wire format: `gt_protocol.hpp` (`GamePacketType`, constants) + `gt_protocol.cpp`
  (`GameUpdatePacket::FromBytes/ToBytes`, `VariantList`, `Make*Packet`, `IncomingPacket::Parse`).
- Auth: `gt_login.cpp` (`FetchServerData`, `ParseTokenInput`, `LoginAndFetchToken`, Google
  refresh/provider flows, `BuildGatewayPacket`/`BuildRedirectPacket`).
- Session handling: `RunConnectedChain` in `bot_engine.cpp` (map parsing `ParseMapData` at
  line 443, join `SendJoinRequest`, ping `SendPingReply`, redirect resolution). Keep the
  packet-type constants and login identity fields consistent across both files.

## Debug pointers
- Bot log lines: `runtime.Log(...)` -> snapshot `runtime.logs` -> `LogsScreen`; verbose
  per-bot debug log: `runtime->DebugLog(cond, line)` -> snapshot `runtime.debug` -> `DebugScreen`
  (`ClearDebugLog` via `NativeBridge.clearBotDebugLog`).
- Session status strings surface in `runtime.status`, `world`, `error`, `luaStatus`, `bfStatus`.
- Common failure spots: login/token parsing (`gt_login.cpp`), redirect leg limit (6), wrong
  protocol constants after a game update, JSON escaping corruption, missing `bot_store.cpp`
  field round-trip, missing `CMakeLists.txt` source entry, wrong Gradle version.
