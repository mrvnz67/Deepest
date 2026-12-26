# Deepest Architecture

This document explains how the Java UI, JNI, C++20 engine, Lua executor, and persistence layer fit together.

## 1. High-Level Overview

Deepest has three main layers:

| Layer | Technology | Responsibility |
|---|---|---|
| **UI** | Pure Java (no AndroidX) | Displays bots, world, inventory, logs, automation, Lua executor, ItemsDB |
| **JNI Bridge** | `libdeepest.so` + `jni_bridge.cpp` | Connects the UI to the engine and converts state to JSON |
| **Engine** | C++20 | Login, ENet, protocol, world parsing, automation, Lua executor, HTTP, persistence |

There are no third-party Gradle dependencies. All widgets use `android.*` and helpers from `Ui.java`.

## 2. UI Flow

### Activity and Ticker

`MainActivity` is the only Activity. Every **400 ms**, the ticker calls:

```text
NativeBridge.snapshot()
  -> jni_bridge.cpp: BuildSnapshot()
  -> JSON state for all bots
  -> Snapshot.load()
  -> currentScreen.refresh()
```

Each `TabScreen` implements:

- `build()` â€” creates views once.
- `refresh()` â€” called every tick; must be cheap and only rebuild when the signature changes.

Main tabs (`TAB_NAMES`): `Bots`, `Lists`, `Proxy`, `Automation`, `Executor`, `ItemsDB`.

Sub-tabs in `BotsScreen`: `Profile`, `World`, `Inventory`, `Logs`, `Debug`.

### Google Login in the UI

`MainActivity` provides Google login assistance:

- `NativeBridge.generateGoogleLink()` creates the login URL.
- The user signs in through a browser, then copies the final URL or the entire page text.
- `NativeBridge.fetchGoogleValidate(url, rid, wk)` extracts the token/validation data.
- The result is used as the identity for Google-mode bots.

The UI does not perform network verification itself; all heavy work happens in native code.

## 3. JNI Bridge

Declarations in `NativeBridge.java` must match the `Java_com_deepest_app_NativeBridge_*` implementations in `jni_bridge.cpp`.

Main functions:

| Function | Purpose |
|---|---|
| `init(filesDir, cacheDir)` | Initializes paths, ItemDb, and native state |
| `snapshot()` | Full JSON snapshot of every bot for the UI |
| `addBot`, `addGrowIdBot`, `setBotConfig` | Account management |
| `startBot`, `stopBot`, `stopAll` | Session lifecycle |
| `warpBot`, `moveBot`, `interactBot`, `dropItem`, `trashItem` | Direct bot actions |
| `setBotAutomation`, `patchBotAutomation` | Full / partial automation updates |
| `setBotLuaScript`, `runBotLua`, `stopBotLua` | Lua execution |
| `generateGoogleLink`, `fetchGoogleValidate`, `validateToken` | Google login |
| `saveBots`, `loadBots` | Manual persistence |
| `itemDbQuery` | Item search from `items.dat` |
| `setScreenSize`, `logBot`, `clearBotDebugLog` | Utilities |

Native also writes a snapshot mirror to `<filesDir>/live_snapshot.json` (throttled to about 500 ms) for debugging.

## 4. Bot Runtime

### Data Structures

**`BotAccount`** (persistent):

- Identity: `name`, `loginMode`, `token`, `username`, `password`, `targetWorld`, `luaScript`.
- Automation: `BotAutomationConfig`.
- Bot and Lua thread handles.

**`BotRuntime`** (live state, guarded by `mu`):

- Connection state: `status`, `world`, `error`, `inWorld`, `loginRejected`, `autoDisconnected`.
- Stats: `gems`, `ping`, `playtime`, `level`.
- World: `tiles`, `tileBg`, `tileExtras`, `worldWidth`, `worldHeight`, `worldVersion`, local position.
- Entities: drops, players, NPCs, inventory, objects.
- Logs: `logs`, `debugLog`.
- Atomics: `running`, `stopRequested`, `warpPending`, `luaRunning`, `luaStopRequested`.
- Lua queues: incoming events and outgoing actions.

### One Thread per Bot

`MultiBotManager::StartBot` â†’ `RunBotSession`:

1. Loop login and obtain a token.
2. `RunConnectedChain`: connect ENet and follow redirects up to **6 legs**.
3. Parse map, inventory, drops, and players.
4. Run the packet loop and automation tick.
5. Auto-reconnect when the connection drops, unless stopped, rejected, `autoDisconnect`, or `autoReconnect == false`.

Threads are never joined on the UI thread. `RetireThread` / `EnsureReaper` join finished threads asynchronously.

### Synchronization

- All mutable `BotRuntime` fields are accessed under `std::lock_guard<std::mutex>`.
- Copy data under the lock, then do slow work (sleep, network, logging) outside it.
- Every loop checks `stopRequested` / `luaStopRequested`.

## 5. Login and Networking

### Login (`gt_login.*`)

- `FetchServerData` retrieves the server list.
- `ParseTokenInput` parses Google tokens or custom identities.
- `LoginAndFetchToken` performs GrowID/Google login and obtains a session token.
- `BuildGatewayPacket` / `BuildRedirectPacket` build gateway/redirect packets.
- The redirect chain may move across several servers before entering a world.

Login modes:

| Mode | Contents |
|---|---|
| `Google Token` | Google token / token record from browser login |
| `GrowID` | Username + password |
| `Custom` | Device identity: `email\|MAC\|RID\|WK\|hash\|platform\|LToken` |

### ENet

- ENet is vendored at `third_party/enet` (source: `github.com/northXD`).
- Protocol constants live in `gt_protocol.hpp`: `kGameVersion = "5.63"`, `kProtocol = 229`, `kFHash`.
- ENet messages: `ServerHello (1)`, `Text (2)`, `GameMessage (3)`, `GameUpdate (4)`, `Track (6)`, `ClientLogRequest (7)`.
- `GameUpdatePacket` is 56 bytes; the `extended` flag means `extraData` follows.
- `VariantList` carries structured data such as inventory and some events.

### HTTP

Native does not open raw HTTP sockets. The flow is:

```text
gt_http.cpp HttpClient
  -> di::android::HttpRequest
  -> Java HttpBridge.request
  -> response returns to native
```

The proxy is configured globally via `SetDiHttpProxy` / `SetGlobalHttpProxy`.

## 6. World Parsing

When `SendMapData` arrives, `ParseMapData` fills:

- `runtime->tiles` â€” foreground tiles.
- `runtime->tileBg` â€” background tiles.
- `runtime->tileExtras` â€” tile extras (door, sign, lock, seed, etc.).
- `worldWidth`, `worldHeight`, `worldVersion`.

Tile updates (`SendTileUpdateData`, `SendTileUpdateDataMultiple`, `TileChangeRequest`) refresh tiles and related extras.

Tile status is stored as bit flags. Internal bit `0x40` is used as the "ready" marker from seed extras; do not change its meaning without updating the parser and snapshot.

Other parsed data:

- **Inventory**: `SendInventoryState`, `ModifyItemInventory`, `ItemChangeObject`.
- **Drops/objects**: world objects and their positions.
- **Players**: `OnSpawn`, `OnSetPos`, `State`, `SetCharacterState`, `OnSetBux`.
- **Tile extras**: `ReadTileString` and `ParseTileExtraInfo` for Door, Sign, Lock, and Seed.
- **NPCs**: the `BotNpcInfo` struct and Lua `getNpc` exist, but there is no complete NPC packet handler yet.

### Fields Intentionally Left as Placeholders

The following fields exist in the struct/Lua API for compatibility with community APIs, but **no parser fills them yet**:

- `NetAvatar`: `quickSlot`, `backpackSlot`, `selectedItem`, `punchId`, `gemsCollected`.
- `getAccesslist`, `getGhost` / `GetGhost` return empty tables.
- `getNPCList` is not registered; only `getNpc` exists.

Do not add speculative parsers without verifying the packet format from the game.

## 7. Lua Executor

### Thread and Events

- One Lua thread per bot running a script (`RunBotLuaScript`).
- The bot thread sends events through `BotRuntime::PushLuaEvent`: `Text`, `RawIncoming`, `RawOutgoing`, `Varlist`, `JoinWorld`.
- The Lua thread processes callbacks/hooks through `BotLuaPump`.
- Lua actions never touch ENet directly; actions enter the `QueueText` / `QueueRaw` queues and are consumed by the bot thread.

### Callbacks and Hooks

- `AddCallback(name, event, fn)` â€” register a named callback.
- `AddHook(event, name, fn)` â€” register a hook for an event (`OnPacket`, `OnVarlist`, `OnRender`, `OnJoinWorld`, `OnUpdate`, `OnRawPacket`, `OnIncomingRawPacket`).
- `RemoveCallback` / `RemoveCallbacks` â€” remove callbacks.
- `runThread(fn)` â€” additional Lua thread; `killThread`, `killAllThreads`, `getThreadsID`.

### Stopping

- `stopBotLua()` sets `luaStopRequested`.
- A Lua count hook checks that flag and aborts the script.
- `sleep(ms)` yields while pumping `BotLuaPump` so callbacks keep running.

## 8. Persistence and Assets

| File | Location | Contents |
|---|---|---|
| `bot.json` | `<filesDir>/bot.json` | Bot list, identities, automation, Lua scripts |
| `live_snapshot.json` | `<filesDir>/live_snapshot.json` | Snapshot mirror for debugging |
| `items.dat` | `<filesDir>/items.dat` | Copied from `assets/items.dat` at startup |
| APK | `app/build/outputs/apk/debug/` | Build output |

`bot.json` uses flat-key JSON (`mini_json.hpp`). Existing keys must not be renamed because old user data depends on them.

## 9. Quick Development Guide

### Adding an Automation Option

1. Add the field + default in `BotAutomationConfig` (`multibot_manager.hpp`).
2. Add the key to `AutomationToJson` and `AutomationFromJson` (`jni_bridge.cpp`).
3. Add save/read handling in `bot_store.cpp`.
4. Add the field, `fromJson`, and `toJson` in `AutomationConfig.java`.
5. Add UI in `AutomationScreen.java`; edit `draft` and call `push()`.
6. Implement it in the `RunConnectedChain` tick (`bot_engine.cpp`).

### Adding a Lua Function

1. Write `BotLuaXxx` in `bot_engine.cpp`.
2. Register it in `RegisterBotLua` with camelCase/PascalCase aliases.
3. Send outbound actions through the runtime queues; never access ENet from the Lua thread.

### Adding a C++ File

Add the source to `add_library(deepest SHARED ...)` in `app/src/main/cpp/CMakeLists.txt`, then rebuild.

### Adding a Snapshot Field

Add it in `BuildSnapshot` (copy under the lock, escape strings) â†’ parse in `Snapshot.java` â†’ display it on the screen.

Build details: [BUILD.md](BUILD.md)  
Lua API details: [LUA_API.md](LUA_API.md)
