<div align="center">

<img src="data/icon.jpeg" width="160" alt="Deepest app icon">

# Deepest

### **Android Multi-Account Bot Client for Growtopia**

**Pure Java UI · C++20 Engine · ENet · Lua 5.4 Executor · JNI Bridge**

[![Platform](https://img.shields.io/badge/Platform-Android%208.0%2B-3DDC84?logo=android&logoColor=white)](https://developer.android.com/)
[![Language](https://img.shields.io/badge/Language-Java%20%2B%20C%2B%2020-007396?logo=openjdk&logoColor=white)](https://isocpp.org/)
[![Build](https://img.shields.io/badge/Build-Gradle%208.13%20%2B%20NDK%2027-02303A?logo=gradle&logoColor=white)](https://gradle.org/)
[![Lua](https://img.shields.io/badge/Lua-5.4-2C2D72?logo=lua&logoColor=white)](https://www.lua.org/)
[![ENet](https://img.shields.io/badge/ENet-northXD-181717?logo=github&logoColor=white)](https://github.com/northXD)
[![License](https://img.shields.io/badge/License-MIT-green?logo=opensourceinitiative&logoColor=white)](LICENSE)

> **Deepest** runs multiple Growtopia accounts on a single Android device with a fast native C++20 engine, a lightweight Java UI, full automation, and a flexible Lua executor.

</div>

---

<a id="toc"></a>
## <img src="https://api.iconify.design/mdi/format-list-bulleted.svg?color=%235b8def" width="22" height="22" alt=""> Table of Contents

- [About the Project](#about)
- [Key Features](#features)
- [Architecture Overview](#architecture)
- [Project Structure](#structure)
- [Build Requirements](#requirements)
- [Build & Install](#build)
- [Bot & Automation Configuration](#configuration)
- [Lua Executor](#lua)
- [Full Documentation](#docs)
- [Credits & Third-Party Libraries](#credits)
- [License](#license)
- [Disclaimer](#disclaimer)

---

<a id="about"></a>
## <img src="https://api.iconify.design/mdi/information-outline.svg?color=%235b8def" width="24" height="24" alt=""> About the Project

**Deepest** is an Android app (`com.deepest.app`) for running multiple Growtopia accounts on one device. The entire UI is built with **pure Java without AndroidX** (programmatic views), while all bot logic, networking, protocol handling, automation, and the Lua executor are written in **C++20**, compiled into `libdeepest.so`, and accessed through **JNI**.

The project combines:

- <img src="https://api.iconify.design/mdi/cellphone.svg?color=%23818cf8" width="18" height="18" alt=""> **Multi-bot manager** — add, configure, start, stop, warp, and monitor multiple bots at once.
- <img src="https://api.iconify.design/mdi/shield-key-outline.svg?color=%23818cf8" width="18" height="18" alt=""> **Flexible login** — Google Token, GrowID (username/password), or Custom identity.
- <img src="https://api.iconify.design/mdi/lightning-bolt-outline.svg?color=%23818cf8" width="18" height="18" alt=""> **Full automation** — auto-farm, auto-collect, rotation farming, PNB, pathfinding, fishing, chemystech, wolf, spam, brute-force ID, world monitoring, and more.
- <img src="https://api.iconify.design/mdi/flask-outline.svg?color=%23818cf8" width="18" height="18" alt=""> **Lua 5.4 executor** — rich Lua APIs for scripting, packet callbacks/hooks, threads, HTTP/webhooks, pathfinding, world manipulation, and bot events.
- <img src="https://api.iconify.design/mdi/database-search-outline.svg?color=%23818cf8" width="18" height="18" alt=""> **World inspector & tools** — inspect tiles, inventory, objects/drops, bot logs, debug logs, and the item database (`items.dat`).

> <img src="https://api.iconify.design/mdi/lightbulb-on-outline.svg?color=%23f5a623" width="18" height="18" alt=""> This project grew out of community protocol research and API compatibility work. It is not an official Growtopia product and is not affiliated with the game's developers.

---

<a id="features"></a>
## <img src="https://api.iconify.design/mdi/star-four-points-outline.svg?color=%235b8def" width="24" height="24" alt=""> Key Features

| Module | Summary |
|---|---|
| <img src="https://api.iconify.design/mdi/account-multiple-outline.svg?color=%23818cf8" width="18" height="18" alt=""> **Multi-Account** | Each bot runs on its own thread; the UI stays light with a 400 ms ticker. |
| <img src="https://api.iconify.design/mdi/shield-key-outline.svg?color=%23818cf8" width="18" height="18" alt=""> **Login & Auth** | Google OAuth/token record, GrowID, custom device identity, server redirects, global proxy. |
| <img src="https://api.iconify.design/mdi/lan-connect.svg?color=%23818cf8" width="18" height="18" alt=""> **ENet Networking** | Direct game connection over ENet, redirect chains up to 6 legs, auto-reconnect. |
| <img src="https://api.iconify.design/mdi/broadcast.svg?color=%23818cf8" width="18" height="18" alt=""> **Bot Service** | Foreground service + wake lock + WiFi lock + notification + overlay to keep sessions alive. |
| <img src="https://api.iconify.design/mdi/map-outline.svg?color=%23818cf8" width="18" height="18" alt=""> **World State** | Parses map data, tile updates, background tiles, tile extras, drops/objects, inventory, players, ping, and gems. |
| <img src="https://api.iconify.design/mdi/cog-outline.svg?color=%23818cf8" width="18" height="18" alt=""> **Automation** | Auto-farm, auto-collect, anti-take gems, fast dice, fishing, pathfinder, rotation, PNB, move, BF ID, spam. |
| <img src="https://api.iconify.design/mdi/eye-outline.svg?color=%23818cf8" width="18" height="18" alt=""> **World Watching** | Moderator detection, auto-disconnect, auto-leave, auto-accept access, mod monitoring. |
| <img src="https://api.iconify.design/mdi/flask-outline.svg?color=%23818cf8" width="18" height="18" alt=""> **Lua Executor** | Embedded Lua 5.4; scripts can read state, send packets, spawn threads, make HTTP requests, send webhooks, and hook events. |
| <img src="https://api.iconify.design/mdi/package-variant-closed.svg?color=%23818cf8" width="18" height="18" alt=""> **Item Database** | Parses `assets/items.dat` for item search, names, types, textures, collision, grow time, and more. |
| <img src="https://api.iconify.design/mdi/monitor-dashboard.svg?color=%23818cf8" width="18" height="18" alt=""> **Complete UI** | Tabs: `Bots`, `Lists`, `Proxy`, `Automation`, `Executor`, `ItemsDB`; bot sub-tabs: Profile, World, Inventory, Logs, Debug. |
| <img src="https://api.iconify.design/mdi/content-save-outline.svg?color=%23818cf8" width="18" height="18" alt=""> **Persistence** | Bot and automation configuration is stored in `<filesDir>/bot.json` using flat JSON. |

---

<a id="architecture"></a>
## <img src="https://api.iconify.design/mdi/cube-outline.svg?color=%235b8def" width="24" height="24" alt=""> Architecture Overview

```mermaid
flowchart LR
    UI["Java UI<br/>MainActivity + Screens"] -->|JNI| Bridge["jni_bridge.cpp"]
    Bridge --> Manager["MultiBotManager"]
    Manager --> BotThread["Bot Thread<br/>bot_engine.cpp"]
    Manager --> LuaThread["Lua Thread<br/>Lua 5.4"]
    BotThread -->|ENet| Server["Growtopia Server"]
    BotThread -->|Snapshot JSON| UI
    LuaThread -->|Queue Text / Raw| BotThread
    BotThread -->|Lua Events| LuaThread
    BotThread -->|HTTP| JavaHttp["Java HttpBridge"]
    Manager --> Store["bot_store.cpp<br/>bot.json"]
```

### Runtime Flow

1. **UI thread** runs a ticker every 400 ms → `NativeBridge.snapshot()` → C++ `BuildSnapshot()` → JSON → `Snapshot.load()` → refresh the active screen.
2. **Bot thread** (one per running bot) performs login → ENet connection → redirect chain → packet loop + automation.
3. **Lua thread** (one per running script) receives events (`Text`, `RawIncoming`, `RawOutgoing`, `Varlist`, `JoinWorld`) and sends actions through a queue (`QueueText` / `QueueRaw`) to the bot thread.
4. **Shared state** lives in `BotRuntime` and is guarded by `std::mutex`; finished threads are retired asynchronously through the reaper.

Full explanation: **[docs/ARSITEKTUR.md](docs/ARSITEKTUR.md)**

---

<a id="structure"></a>
## <img src="https://api.iconify.design/mdi/folder-outline.svg?color=%235b8def" width="24" height="24" alt=""> Project Structure

```text
Deepest/
├─ README.md                           # main page (this file)
├─ LICENSE                             # MIT License
├─ docs/                               # full documentation
├─ app/
│  ├─ build.gradle
│  └─ src/main/
│     ├─ AndroidManifest.xml
│     ├─ assets/
│     │  └─ items.dat                  # Growtopia item database
│     ├─ java/com/deepest/app/         # pure Java UI
│     │  ├─ MainActivity.java          # main activity, tabs, ticker, Google login
│     │  ├─ BotsScreen.java            # bot list + sub-tabs
│     │  ├─ ProfileScreen.java         # bot profile & configuration
│     │  ├─ AutomationScreen.java      # automation UI
│     │  ├─ LuaScreen.java             # Lua editor & runner
│     │  ├─ ProxyScreen.java           # global proxy settings
│     │  ├─ ItemsDbScreen.java         # item search
│     │  ├─ WorldView.java             # world view
│     │  ├─ InventoryScreen.java       # bot inventory
│     │  ├─ LogsScreen.java            # bot logs
│     │  ├─ DebugScreen.java           # debug log
│     │  ├─ BotService.java            # foreground service
│     │  ├─ NativeBridge.java          # JNI declarations
│     │  ├─ HttpBridge.java            # HTTP from native via Java
│     │  ├─ Snapshot.java              # snapshot JSON model
│     │  ├─ AutomationConfig.java      # mirror of BotAutomationConfig
│     │  └─ Ui.java                    # theme & widget helpers
│     └─ cpp/                          # C++20 engine
│        ├─ CMakeLists.txt
│        ├─ multibot_manager.hpp/.cpp  # BotRuntime, BotAccount, automation config
│        ├─ bot_engine.cpp/.hpp        # ENet client, packet loop, automation, Lua API
│        ├─ gt_protocol.cpp/.hpp       # game protocol, GameUpdatePacket, VariantList
│        ├─ gt_login.cpp/.hpp          # login, token, server discovery, redirects
│        ├─ gt_http.cpp/.hpp           # cookie-aware HTTP client
│        ├─ itemdb.cpp/.hpp            # items.dat parser
│        ├─ bot_store.cpp/.hpp         # bot.json persistence
│        ├─ jni_bridge.cpp             # JNI entry points & BuildSnapshot
│        ├─ jni_util.cpp/.hpp          # JNI utilities & HttpBridge
│        ├─ native_compat.cpp/.hpp     # Android shims
│        ├─ mini_json.hpp              # lightweight JSON helpers
│        ├─ compat.hpp                 # platform compatibility
│        └─ third_party/
│           ├─ enet/                   # ENet (source: github.com/northXD)
│           └─ lua54/                  # Lua 5.4 (lua.org)
├─ build.gradle
├─ settings.gradle
└─ gradle.properties
```

File-by-file explanation: **[docs/ARSITEKTUR.md](docs/ARSITEKTUR.md)**

---

<a id="requirements"></a>
## <img src="https://api.iconify.design/mdi/wrench-outline.svg?color=%235b8def" width="24" height="24" alt=""> Build Requirements

| Component | Version / Location |
|---|---|
| Android SDK | compileSdk **36**, buildTools **36.1.0** |
| Android NDK | **27.0.12077973** |
| CMake | **3.22.1** |
| Gradle | **8.13** (do not use Gradle 9.x; AGP 8.13.2 is incompatible) |
| Android Gradle Plugin | **8.13.2** |
| JDK for Gradle | JDK 21 (Android Studio JBR); Java compile target **17** |
| Min SDK | 26 (Android 8.0) |
| Target SDK | 35 |
| ABI | `arm64-v8a`, `x86_64` |
| C++ | C++20 (`-O2 -fexceptions -frtti`) |

> <img src="https://api.iconify.design/mdi/alert-outline.svg?color=%23f5a623" width="18" height="18" alt=""> This repository has no Gradle Wrapper. Use Gradle 8.13 available on your machine or CI.

---

<a id="build"></a>
## <img src="https://api.iconify.design/mdi/rocket-launch-outline.svg?color=%235b8def" width="24" height="24" alt=""> Build & Install

### 1. Build the Debug APK

**Windows PowerShell:**

```powershell
& 'C:\Users\HYPE AMD\.gradle\wrapper\dists\gradle-8.13-bin\5xuhj0ry160q40clulazy9h7d\gradle-8.13\bin\gradle.bat' :app:assembleDebug --console=plain
```

Or, if `gradle` 8.13 is on your `PATH`:

```bash
gradle :app:assembleDebug --console=plain
```

APK output:

```text
app/build/outputs/apk/debug/app-debug.apk
```

### 2. Install on a Device/Emulator

```powershell
& 'C:\Users\HYPE AMD\AppData\Local\Android\Sdk\platform-tools\adb.exe' install -r 'app\build\outputs\apk\debug\app-debug.apk'
```

Or:

```bash
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

### 3. Debug Logs

```bash
adb logcat -s Deepest
```

Build details, Gradle configuration, and troubleshooting: **[docs/BUILD.md](docs/BUILD.md)**

---

<a id="configuration"></a>
## <img src="https://api.iconify.design/mdi/cog-outline.svg?color=%235b8def" width="24" height="24" alt=""> Bot & Automation Configuration

Bot configuration is stored in `<filesDir>/bot.json`. Main fields:

- **Identity**: `name`, `loginMode` (`google` / `growid` / custom), `token`, `username`, `password`, `targetWorld`, `luaScript`.
- **Auto Farm**: `autoFarm`, `itemId`, `punchDelayMs`, `placeDelayMs`, `put`, `breakBlocks`, `collect`, `box[25]`.
- **Collect**: `autoCollect`, `collectRadius`, `collectDelayMs`, `antiTakeGems`.
- **Rotation**: `rotationEnabled`, `rotationWorld`, `rotationStorageWorld*`, `rotationBlockId`, `rotationSeedId`, `rotationHits`, per-stage delays, scan width & direction, `rotationDropWTW`, `rotationDoorBlockId*`.
- **Other modules**: fishing, chemystech, wolf, spam, BF ID, move, auto-disconnect, auto-leave, auto-accept access, auto-reconnect, debug mask.

Full field list, meanings, and values: **[docs/AUTOMATION.md](docs/AUTOMATION.md)**

---

<a id="lua"></a>
## <img src="https://api.iconify.design/mdi/flask-outline.svg?color=%235b8def" width="24" height="24" alt=""> Lua Executor

Deepest embeds **Lua 5.4** and exposes global APIs (camelCase & PascalCase) for bot scripting:

```lua
-- Example: log position, inventory, and tile
local me = getLocal()
log("I am at " .. me.tile_x .. "," .. me.tile_y)

for _, item in pairs(getInventory()) do
    log(item.id .. " x" .. item.amount)
end

local t = getTile(10, 5)
log("FG=" .. t.fg .. " BG=" .. t.bg .. " flags=" .. t.flags)

-- Send a text packet
sendText("action|say\n|Hello from Deepest!")
```

API categories: networking, world/tiles, players/objects/inventory, item info, pathfinding, callbacks/hooks, threads, HTTP/webhooks, proxy/device identity, utilities.

Full reference of functions, aliases, events, and data structures: **[docs/LUA_API.md](docs/LUA_API.md)**

---

<a id="docs"></a>
## <img src="https://api.iconify.design/mdi/book-open-page-variant-outline.svg?color=%235b8def" width="24" height="24" alt=""> Full Documentation

| Document | Contents |
|---|---|
| [docs/ARSITEKTUR.md](docs/ARSITEKTUR.md) | UI, JNI, bot thread, Lua thread, shared state, persistence |
| [docs/BUILD.md](docs/BUILD.md) | Build requirements, build steps, configuration, adding sources/JNI |
| [docs/AUTOMATION.md](docs/AUTOMATION.md) | All automation modules and their configuration |
| [docs/LUA_API.md](docs/LUA_API.md) | Lua API list, structs, events/callbacks, script examples |
| [docs/PROTOKOL.md](docs/PROTOKOL.md) | Game protocol, packet types, login flow, map/tile parsing, compatibility notes |
| [docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md) | Common build, login, connection, Lua, and debugging issues |
| [docs/KREDIT_DAN_LISENSI.md](docs/KREDIT_DAN_LISENSI.md) | Third-party libraries, community references, and licenses |

---

<a id="credits"></a>
## <img src="https://api.iconify.design/mdi/heart-outline.svg?color=%235b8def" width="24" height="24" alt=""> Credits & Third-Party Libraries

| Component | Source | Notes |
|---|---|---|
| **ENet** | [github.com/northXD](https://github.com/northXD) | UDP networking library vendored at `app/src/main/cpp/third_party/enet` (including the SOCKS5 stub `nxrth_socks5`). |
| **Lua 5.4** | [lua.org](https://www.lua.org/) | Embedded scripting engine, source vendored at `third_party/lua54`. |
| **Android SDK / NDK / CMake** | Google / Kitware | Native build toolchain. |
| **Gradle & Android Gradle Plugin** | Gradle / Google | Build system. |
| **Community References** | Growlauncher API Docs (IniEyyy / PowerKuy), nxrth, DeepInternal, osgt, and other community documentation | Used to compare protocol/API behavior; not a replacement for the base code. |
| **items.dat** | Game assets | Item data for `ItemDb`. |

License and attribution details: **[docs/KREDIT_DAN_LISENSI.md](docs/KREDIT_DAN_LISENSI.md)**

---

<a id="license"></a>
## <img src="https://api.iconify.design/mdi/license.svg?color=%235b8def" width="24" height="24" alt=""> License

This project is released under the **MIT License**. See [LICENSE](LICENSE) for the full text.

Vendored third-party components keep their own licenses: ENet (MIT) and Lua 5.4 (MIT). See [docs/KREDIT_DAN_LISENSI.md](docs/KREDIT_DAN_LISENSI.md) for attribution details.

---

<a id="disclaimer"></a>
## <img src="https://api.iconify.design/mdi/alert-outline.svg?color=%235b8def" width="24" height="24" alt=""> Disclaimer

This project is intended for **research, learning, and internal testing**. Using bots or automation on third-party services may violate their terms of service. You are fully responsible for how you use this project. This project is **not affiliated** with Growtopia, Ubisoft, or the owners of any related trademarks.

<div align="center">

### Deepest
**Java UI · C++20 Engine · ENet · Lua 5.4**

</div>
