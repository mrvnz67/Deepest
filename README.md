<div align="center">

# 🤖 Deepest

### **Android Multi-Account Bot Client untuk Growtopia**

**UI Java murni · Engine C++20 · ENet · Lua 5.4 Executor · JNI Bridge**

[![Platform](https://img.shields.io/badge/Platform-Android%208.0%2B-3DDC84?logo=android&logoColor=white)](https://developer.android.com/)
[![Language](https://img.shields.io/badge/Language-Java%20%2B%20C%2B%2020-007396?logo=openjdk&logoColor=white)](https://isocpp.org/)
[![Build](https://img.shields.io/badge/Build-Gradle%208.13%20%2B%20NDK%2027-02303A?logo=gradle&logoColor=white)](https://gradle.org/)
[![Lua](https://img.shields.io/badge/Lua-5.4-2C2D72?logo=lua&logoColor=white)](https://www.lua.org/)
[![ENet](https://img.shields.io/badge/ENet-northXD-181717?logo=github&logoColor=white)](https://github.com/northXD)
[![License](https://img.shields.io/badge/License-Educational%20%2F%20Riset-orange)](#-disclaimer)

> **Deepest** menjalankan banyak akun Growtopia dalam satu perangkat Android dengan engine native C++20 yang cepat, UI Java ringan, automation lengkap, dan Lua executor yang fleksibel.

</div>

---

## 📑 Daftar Isi

- [✨ Tentang Project](#-tentang-project)
- [🎯 Fitur Utama](#-fitur-utama)
- [🧠 Arsitektur Singkat](#-arsitektur-singkat)
- [🗂️ Struktur Project](#️-struktur-project)
- [🛠️ Persyaratan Build](#️-persyaratan-build)
- [🚀 Cara Build & Install](#-cara-build--install)
- [⚙️ Konfigurasi Bot & Automation](#️-konfigurasi-bot--automation)
- [🧪 Lua Executor](#-lua-executor)
- [📚 Dokumentasi Lengkap](#-dokumentasi-lengkap)
- [🙏 Kredit & Library Pihak Ketiga](#-kredit--library-pihak-ketiga)
- [⚠️ Disclaimer](#️-disclaimer)

---

## ✨ Tentang Project

**Deepest** adalah aplikasi Android (`com.deepest.app`) untuk menjalankan banyak akun Growtopia dalam satu perangkat. Seluruh tampilan dibuat dengan **Java murni tanpa AndroidX** (programmatic view), sedangkan seluruh logika bot, jaringan, protokol, automation, dan Lua executor ditulis dalam **C++20** lalu dikompilasi menjadi `libdeepest.so` dan diakses lewat **JNI**.

Project ini menggabungkan:

- 🤖 **Multi-bot manager** — tambah, atur, jalankan, hentikan, warp, dan pantau banyak bot sekaligus.
- 🔐 **Login fleksibel** — Google Token, GrowID (username/password), atau Custom identity.
- ⚡ **Automation lengkap** — auto-farm, auto-collect, rotation farming, PNB, pathfinding, fishing, chemystech, wolf, spam, brute-force ID, monitoring world, dan lain-lain.
- 🧪 **Lua 5.4 executor** — API Lua yang kaya untuk scripting, callback/hook packet, thread, HTTP/webhook, pathfinding, manipulasi world, dan event bot.
- 🔎 **World inspector & tools** — lihat tile, inventory, object/drop, log bot, debug log, dan database item (`items.dat`).

> 💡 Project ini lahir dari riset protokol dan kompatibilitas API komunitas. Bukan produk resmi Growtopia dan tidak berafiliasi dengan pengembang game.

---

## 🎯 Fitur Utama

| 🧩 Modul | 📝 Ringkasan |
|---|---|
| 🤖 **Multi-Account** | Satu bot berjalan di thread sendiri; UI tetap ringan dengan ticker 400 ms. |
| 🔐 **Login & Auth** | Google OAuth/token record, GrowID, custom device identity, redirect server, proxy global. |
| 🌐 **ENet Networking** | Koneksi game langsung lewat ENet, redirect chain hingga 6 leg, auto-reconnect. |
| 📡 **Bot Service** | Foreground service + wake lock + WiFi lock + notifikasi + overlay agar sesi tetap hidup. |
| 🗺️ **World State** | Parse map data, tile update, background tile, tile extra, drop/object, inventory, pemain, ping, gems. |
| ⚙️ **Automation** | Auto-farm, auto-collect, anti-take gems, fast dice, fishing, pathfinder, rotation, PNB, move, BF ID, spam. |
| 👀 **World Watching** | Deteksi moderator, auto-disconnect, auto-leave, auto-accept access, mod monitoring. |
| 🧪 **Lua Executor** | Lua 5.4 tertanam; script bisa akses state, kirim packet, bikin thread, HTTP request, webhook, dan hook event. |
| 📦 **Item Database** | Parser `assets/items.dat` untuk pencarian item, nama, tipe, texture, collision, grow time, dll. |
| 🖥️ **UI Lengkap** | Tab `Bots`, `Lists`, `Proxy`, `Automation`, `Executor`, `ItemsDB`; sub-tab bot: Profil, World, Inventory, Logs, Debug. |
| 💾 **Persistensi** | Konfigurasi bot & automation disimpan di `<filesDir>/bot.json` dengan format JSON datar. |

---

## 🧠 Arsitektur Singkat

```mermaid
flowchart LR
    UI["🖥️ Java UI<br/>MainActivity + Screens"] -->|JNI| Bridge["🔌 jni_bridge.cpp"]
    Bridge --> Manager["🧠 MultiBotManager"]
    Manager --> BotThread["🤖 Bot Thread<br/>bot_engine.cpp"]
    Manager --> LuaThread["🧪 Lua Thread<br/>Lua 5.4"]
    BotThread -->|ENet| Server["🌐 Growtopia Server"]
    BotThread -->|📸 Snapshot JSON| UI
    LuaThread -->|📤 Queue Text / Raw| BotThread
    BotThread -->|🔔 Lua Events| LuaThread
    BotThread -->|HTTP| JavaHttp["🌍 Java HttpBridge"]
    Manager --> Store["💾 bot_store.cpp<br/>bot.json"]
```

### 🔄 Alur Runtime

1. **🖥️ UI thread** menjalankan ticker setiap 400 ms → `NativeBridge.snapshot()` → C++ `BuildSnapshot()` → JSON → `Snapshot.load()` → refresh layar aktif.
2. **🤖 Bot thread** (satu per bot aktif) menjalankan login → koneksi ENet → redirect chain → loop packet & automation.
3. **🧪 Lua thread** (satu per script aktif) menerima event (`Text`, `RawIncoming`, `RawOutgoing`, `Varlist`, `JoinWorld`) dan mengirim aksi lewat queue (`QueueText` / `QueueRaw`) ke bot thread.
4. **🔒 Shared state** disimpan di `BotRuntime` dan dilindungi `std::mutex`; thread selesai di-retire asynchronous lewat reaper.

📖 Penjelasan lengkap: **[docs/ARSITEKTUR.md](docs/ARSITEKTUR.md)**

---

## 🗂️ Struktur Project

```text
Deepest/
├─ 📄 README.md                        # halaman utama (file ini)
├─ 📁 docs/                            # dokumentasi lengkap bahasa Indonesia
├─ 📦 app/
│  ├─ build.gradle
│  └─ src/main/
│     ├─ AndroidManifest.xml
│     ├─ 🗃️ assets/
│     │  └─ items.dat                  # database item Growtopia
│     ├─ ☕ java/com/deepest/app/       # UI Java murni
│     │  ├─ MainActivity.java          # activity utama, tab, ticker, login Google
│     │  ├─ BotsScreen.java            # daftar bot + sub-tab
│     │  ├─ ProfileScreen.java         # profil & konfigurasi bot
│     │  ├─ AutomationScreen.java      # UI automation
│     │  ├─ LuaScreen.java             # editor & runner Lua
│     │  ├─ ProxyScreen.java           # pengaturan proxy global
│     │  ├─ ItemsDbScreen.java         # pencarian item
│     │  ├─ WorldView.java             # tampilan world
│     │  ├─ InventoryScreen.java       # inventory bot
│     │  ├─ LogsScreen.java            # log bot
│     │  ├─ DebugScreen.java           # debug log
│     │  ├─ BotService.java            # foreground service
│     │  ├─ NativeBridge.java          # deklarasi JNI
│     │  ├─ HttpBridge.java            # HTTP dari native via Java
│     │  ├─ Snapshot.java              # model snapshot JSON
│     │  ├─ AutomationConfig.java      # mirror BotAutomationConfig
│     │  └─ Ui.java                    # helper tema & widget
│     └─ ⚙️ cpp/                       # engine C++20
│        ├─ CMakeLists.txt
│        ├─ multibot_manager.hpp/.cpp  # BotRuntime, BotAccount, automation config
│        ├─ bot_engine.cpp/.hpp        # ENet client, packet loop, automation, Lua API
│        ├─ gt_protocol.cpp/.hpp       # protokol game, GameUpdatePacket, VariantList
│        ├─ gt_login.cpp/.hpp          # login, token, server discovery, redirect
│        ├─ gt_http.cpp/.hpp           # HTTP client cookie-aware
│        ├─ itemdb.cpp/.hpp            # parser items.dat
│        ├─ bot_store.cpp/.hpp         # persistensi bot.json
│        ├─ jni_bridge.cpp             # entry point JNI & BuildSnapshot
│        ├─ jni_util.cpp/.hpp          # util JNI & HttpBridge
│        ├─ native_compat.cpp/.hpp     # shim Android
│        ├─ mini_json.hpp              # JSON helper ringan
│        ├─ compat.hpp                 # kompatibilitas platform
│        └─ 📚 third_party/
│           ├─ enet/                   # ENet (sumber: github.com/northXD)
│           └─ lua54/                  # Lua 5.4 (lua.org)
├─ build.gradle
├─ settings.gradle
└─ gradle.properties
```

📖 Penjelasan tiap file: **[docs/ARSITEKTUR.md](docs/ARSITEKTUR.md)**

---

## 🛠️ Persyaratan Build

| 🧰 Komponen | 📌 Versi / Lokasi |
|---|---|
| 📱 Android SDK | compileSdk **36**, buildTools **36.1.0** |
| ⚙️ Android NDK | **27.0.12077973** |
| 🔧 CMake | **3.22.1** |
| 🐘 Gradle | **8.13** (jangan Gradle 9.x; AGP 8.13.2 tidak kompatibel) |
| 🧩 Android Gradle Plugin | **8.13.2** |
| ☕ JDK untuk Gradle | JDK 21 (Android Studio JBR); target compile Java **17** |
| 📱 Min SDK | 26 (Android 8.0) |
| 🎯 Target SDK | 35 |
| 🧬 ABI | `arm64-v8a`, `x86_64` |
| ⚡ C++ | C++20 (`-O2 -fexceptions -frtti`) |

> ⚠️ Tidak ada Gradle Wrapper di repo ini. Gunakan Gradle 8.13 yang tersedia di mesin/CI.

---

## 🚀 Cara Build & Install

### 1️⃣ Build Debug APK

**Windows PowerShell:**

```powershell
& 'C:\Users\HYPE AMD\.gradle\wrapper\dists\gradle-8.13-bin\5xuhj0ry160q40clulazy9h7d\gradle-8.13\bin\gradle.bat' :app:assembleDebug --console=plain
```

Atau, jika `gradle` 8.13 ada di `PATH`:

```bash
gradle :app:assembleDebug --console=plain
```

📦 Output APK:

```text
app/build/outputs/apk/debug/app-debug.apk
```

### 2️⃣ Install ke Perangkat/Emulator

```powershell
& 'C:\Users\HYPE AMD\AppData\Local\Android\Sdk\platform-tools\adb.exe' install -r 'app\build\outputs\apk\debug\app-debug.apk'
```

Atau:

```bash
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

### 3️⃣ Debug Log

```bash
adb logcat -s Deepest
```

📖 Detail build, konfigurasi Gradle, dan troubleshooting: **[docs/BUILD.md](docs/BUILD.md)**

---

## ⚙️ Konfigurasi Bot & Automation

Konfigurasi bot disimpan di `<filesDir>/bot.json`. Field utama:

- 🪪 **Identitas**: `name`, `loginMode` (`google` / `growid` / custom), `token`, `username`, `password`, `targetWorld`, `luaScript`.
- 🌱 **Auto Farm**: `autoFarm`, `itemId`, `punchDelayMs`, `placeDelayMs`, `put`, `breakBlocks`, `collect`, `box[25]`.
- 🧲 **Collect**: `autoCollect`, `collectRadius`, `collectDelayMs`, `antiTakeGems`.
- 🔁 **Rotation**: `rotationEnabled`, `rotationWorld`, `rotationStorageWorld*`, `rotationBlockId`, `rotationSeedId`, `rotationHits`, delay per tahap, lebar & arah scan, `rotationDropWTW`, `rotationDoorBlockId*`.
- 🧩 **Modul lain**: fishing, chemystech, wolf, spam, BF ID, move, auto-disconnect, auto-leave, auto-accept access, auto-reconnect, debug mask.

📖 Daftar lengkap field, arti, dan nilainya: **[docs/AUTOMATION.md](docs/AUTOMATION.md)**

---

## 🧪 Lua Executor

Deepest menanamkan **Lua 5.4** dan menyediakan API global (camelCase & PascalCase) untuk kebutuhan bot:

```lua
-- 🧪 Contoh: log posisi, inventory, dan tile
local me = getLocal()
log("Saya di " .. me.tile_x .. "," .. me.tile_y)

for _, item in pairs(getInventory()) do
    log(item.id .. " x" .. item.amount)
end

local t = getTile(10, 5)
log("FG=" .. t.fg .. " BG=" .. t.bg .. " flags=" .. t.flags)

-- 📤 Kirim text packet
sendText("action|say\n|Hello from Deepest!")
```

📚 Kategori API: networking, world/tile, players/objects/inventory, item info, pathfinding, callback/hook, thread, HTTP/webhook, proxy/device identity, utility.

📖 Referensi lengkap fungsi, alias, event, dan struktur data: **[docs/LUA_API.md](docs/LUA_API.md)**

---

## 📚 Dokumentasi Lengkap

| 📘 Dokumen | 🧭 Isi |
|---|---|
| 🏗️ [docs/ARSITEKTUR.md](docs/ARSITEKTUR.md) | Arsitektur UI, JNI, bot thread, Lua thread, shared state, persistensi |
| 🛠️ [docs/BUILD.md](docs/BUILD.md) | Persyaratan build, langkah build, konfigurasi, menambah source/JNI |
| ⚙️ [docs/AUTOMATION.md](docs/AUTOMATION.md) | Semua modul automation dan konfigurasinya |
| 🧪 [docs/LUA_API.md](docs/LUA_API.md) | Daftar API Lua, struct, event/callback, contoh script |
| 📡 [docs/PROTOKOL.md](docs/PROTOKOL.md) | Protokol game, packet type, login flow, map/tile parsing, catatan kompatibilitas |
| 🩺 [docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md) | Masalah umum build, login, koneksi, Lua, dan cara debug |
| 🙏 [docs/KREDIT_DAN_LISENSI.md](docs/KREDIT_DAN_LISENSI.md) | Kredit library pihak ketiga, referensi komunitas, dan lisensi |

---

## 🙏 Kredit & Library Pihak Ketiga

| 🧩 Komponen | 🔗 Sumber | 📝 Catatan |
|---|---|---|
| 🌐 **ENet** | [github.com/northXD](https://github.com/northXD) | Library networking UDP yang di-vendor di `app/src/main/cpp/third_party/enet` (termasuk stub SOCKS5 `nxrth_socks5`). |
| 🧪 **Lua 5.4** | [lua.org](https://www.lua.org/) | Embedded scripting engine, source di-vendor di `third_party/lua54`. |
| 🛠️ **Android SDK / NDK / CMake** | Google / Kitware | Toolchain build native. |
| 🐘 **Gradle & Android Gradle Plugin** | Gradle / Google | Build system. |
| 📖 **Referensi Komunitas** | Growlauncher API Docs (IniEyyy / PowerKuy), nxrth, DeepInternal, osgt, dan dokumentasi komunitas lain | Pembanding perilaku protokol/API; bukan pengganti basecode. |
| 📦 **items.dat** | Aset game | Data item untuk `ItemDb`. |

📖 Detail lisensi & atribusi: **[docs/KREDIT_DAN_LISENSI.md](docs/KREDIT_DAN_LISENSI.md)**

---

## ⚠️ Disclaimer

Project ini dibuat untuk **tujuan riset, pembelajaran, dan pengujian internal**. Penggunaan bot/automation pada layanan pihak ketiga dapat melanggar ketentuan layanan mereka. Pengguna bertanggung jawab penuh atas penggunaan project ini. Project ini **tidak berafiliasi** dengan Growtopia, Ubisoft, atau pemilik merek terkait.

<div align="center">

### 🤖 Deepest
**Java UI · C++20 Engine · ENet · Lua 5.4**

</div>
