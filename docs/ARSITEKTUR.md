# Arsitektur Deepest

Dokumen ini menjelaskan bagaimana UI Java, JNI, engine C++20, Lua executor, dan penyimpanan data saling terhubung.

## 1. Gambaran Besar

Deepest terdiri dari tiga lapisan utama:

| Lapisan | Teknologi | Tanggung jawab |
|---|---|---|
| **UI** | Java murni (tanpa AndroidX) | Menampilkan bot, world, inventory, log, automation, executor Lua, ItemsDB |
| **JNI Bridge** | `libdeepest.so` + `jni_bridge.cpp` | Menghubungkan UI dengan engine, mengubah state menjadi JSON |
| **Engine** | C++20 | Login, ENet, protokol, parsing world, automation, Lua executor, HTTP, persistensi |

Tidak ada dependency Gradle pihak ketiga. Semua widget memakai `android.*` dan helper di `Ui.java`.

## 2. Alur UI

### Activity dan Ticker

`MainActivity` adalah satu-satunya Activity. Setiap **400 ms**, ticker memanggil:

```text
NativeBridge.snapshot()
  -> jni_bridge.cpp: BuildSnapshot()
  -> JSON state seluruh bot
  -> Snapshot.load()
  -> currentScreen.refresh()
```

Setiap `TabScreen` mengimplementasikan:

- `build()` — membuat view sekali.
- `refresh()` — dipanggil setiap tick; harus murah dan hanya rebuild jika signature berubah.

Tab utama (`TAB_NAMES`): `Bots`, `Lists`, `Proxy`, `Automation`, `Executor`, `ItemsDB`.

Sub-tab pada `BotsScreen`: `Profil`, `World`, `Inventory`, `Logs`, `Debug`.

### Login Google di UI

`MainActivity` menyediakan bantuan login Google:

- `NativeBridge.generateGoogleLink()` membuat URL login.
- Pengguna login di browser, lalu menyalin URL akhir atau seluruh teks halaman.
- `NativeBridge.fetchGoogleValidate(url, rid, wk)` mengekstrak token/validasi.
- Hasilnya dipakai sebagai identitas bot mode Google.

UI tidak melakukan verifikasi jaringan sendiri; semua proses berat ada di native.

## 3. JNI Bridge

Deklarasi di `NativeBridge.java` harus cocok persis dengan implementasi `Java_com_deepest_app_NativeBridge_*` di `jni_bridge.cpp`.

Fungsi utama:

| Fungsi | Kegunaan |
|---|---|
| `init(filesDir, cacheDir)` | Inisialisasi path, ItemDb, dan state native |
| `snapshot()` | JSON lengkap seluruh bot untuk UI |
| `addBot`, `addGrowIdBot`, `setBotConfig` | Manajemen akun |
| `startBot`, `stopBot`, `stopAll` | Siklus hidup sesi |
| `warpBot`, `moveBot`, `interactBot`, `dropItem`, `trashItem` | Aksi langsung ke bot |
| `setBotAutomation`, `patchBotAutomation` | Update automation penuh / parsial |
| `setBotLuaScript`, `runBotLua`, `stopBotLua` | Eksekusi Lua |
| `generateGoogleLink`, `fetchGoogleValidate`, `validateToken` | Login Google |
| `saveBots`, `loadBots` | Persistensi manual |
| `itemDbQuery` | Pencarian item dari `items.dat` |
| `setScreenSize`, `logBot`, `clearBotDebugLog` | Utilitas |

Native juga menulis mirror snapshot ke `<filesDir>/live_snapshot.json` (di-throttle sekitar 500 ms) untuk debugging.

## 4. Runtime Bot

### Struktur Data

**`BotAccount`** (persisten):

- Identitas: `name`, `loginMode`, `token`, `username`, `password`, `targetWorld`, `luaScript`.
- Automation: `BotAutomationConfig`.
- Handle thread bot & Lua.

**`BotRuntime`** (live, dilindungi `mu`):

- Status koneksi: `status`, `world`, `error`, `inWorld`, `loginRejected`, `autoDisconnected`.
- Statistik: `gems`, `ping`, `playtime`.
- World: `tiles`, `tileBg`, `tileExtras`, `worldWidth`, `worldHeight`, `worldVersion`, posisi lokal.
- Entity: drops, pemain, NPC, inventory, object.
- Log: `logs`, `debugLog`.
- Atomik: `running`, `stopRequested`, `warpPending`, `luaRunning`, `luaStopRequested`.
- Queue Lua: event masuk dan aksi keluar.

### Satu Thread per Bot

`MultiBotManager::StartBot` → `RunBotSession`:

1. Loop login dan ambil token.
2. `RunConnectedChain`: koneksi ENet, ikuti redirect hingga **6 leg**.
3. Parse map, inventory, drop, pemain.
4. Jalankan packet loop + tick automation.
5. Auto-reconnect jika koneksi putus, kecuali dihentikan, ditolak, `autoDisconnect`, atau `autoReconnect == false`.

Thread tidak pernah di-join dari UI thread. `RetireThread` / `EnsureReaper` melakukan join selesai secara asynchronous.

### Sinkronisasi

- Semua field mutable `BotRuntime` diakses dengan `std::lock_guard<std::mutex>`.
- Salin data di bawah lock, lalu lakukan pekerjaan lambat (sleep, network, logging) di luar lock.
- Semua loop memeriksa `stopRequested` / `luaStopRequested`.

## 5. Login dan Jaringan

### Login (`gt_login.*`)

- `FetchServerData` mengambil daftar server.
- `ParseTokenInput` mem-parse token Google atau identitas custom.
- `LoginAndFetchToken` melakukan login GrowID/Google dan mengambil token sesi.
- `BuildGatewayPacket` / `BuildRedirectPacket` membangun paket gateway/redirect.
- Redirect chain dapat berpindah server beberapa kali sebelum masuk world.

Mode login:

| Mode | Isi |
|---|---|
| `Google Token` | Token Google / token record hasil login browser |
| `GrowID` | Username + password |
| `Custom` | Identitas perangkat: `email\|MAC\|RID\|WK\|hash\|platform\|LToken` |

### ENet

- Library ENet di-vendor di `third_party/enet` (sumber: `github.com/northXD`).
- Konstanta protokol di `gt_protocol.hpp`: `kGameVersion = "5.63"`, `kProtocol = 229`, `kFHash`.
- Pesan ENet: `ServerHello (1)`, `Text (2)`, `GameMessage (3)`, `GameUpdate (4)`, `Track (6)`, `ClientLogRequest (7)`.
- `GameUpdatePacket` berukuran 56 byte; `extended` flag menandakan ada `extraData`.
- `VariantList` dipakai untuk data berstruktur seperti inventory dan beberapa event.

### HTTP

Native tidak membuka socket HTTP langsung. Alur:

```text
gt_http.cpp HttpClient
  -> di::android::HttpRequest
  -> Java HttpBridge.request
  -> response kembali ke native
```

Proxy diatur global melalui `SetDiHttpProxy` / `SetGlobalHttpProxy`.

## 6. Parsing World

Saat `SendMapData` diterima, `ParseMapData` mengisi:

- `runtime->tiles` — foreground tile.
- `runtime->tileBg` — background tile.
- `runtime->tileExtras` — tile extra (door, sign, lock, seed, dll).
- `worldWidth`, `worldHeight`, `worldVersion`.

Update tile (`SendTileUpdateData`, `SendTileUpdateDataMultiple`, `TileChangeRequest`) memperbarui tile dan extra terkait.

Status tile disimpan sebagai bit flag. Bit internal `0x40` dipakai sebagai penanda "ready" dari seed extra; jangan mengubah maknanya tanpa menyesuaikan parser dan snapshot.

Data lain yang di-parse:

- **Inventory**: `SendInventoryState`, `ModifyItemInventory`, `ItemChangeObject`.
- **Drop/object**: object pada world dan posisinya.
- **Pemain**: `OnSpawn`, `OnSetPos`, `State`, `SetCharacterState`, `OnSetBux`.
- **Tile extra**: `ReadTileString` dan `ParseTileExtraInfo` untuk Door, Sign, Lock, Seed.
- **NPC**: struktur `BotNpcInfo` dan Lua `getNpc` tersedia; belum ada handler packet NPC yang lengkap.

### Field yang Sengaja Masih Placeholder

Field berikut ada di struktur/Lua agar kompatibel dengan API komunitas, tetapi **belum diisi parser**:

- `NetAvatar`: `quickSlot`, `backpackSlot`, `selectedItem`, `punchId`, `gemsCollected`.
- `getAccesslist`, `getGhost` / `GetGhost` mengembalikan tabel kosong.
- `getNPCList` belum diregistrasi; yang ada hanya `getNpc`.

Jangan menambah parser spekulatif tanpa verifikasi format packet dari game.

## 7. Lua Executor

### Thread dan Event

- Satu thread Lua per bot yang menjalankan script (`RunBotLuaScript`).
- Bot thread mengirim event lewat `BotRuntime::PushLuaEvent`: `Text`, `RawIncoming`, `RawOutgoing`, `Varlist`, `JoinWorld`.
- Lua thread memproses callback/hook lewat `BotLuaPump`.
- Aksi Lua tidak menyentuh ENet langsung; aksi masuk queue `QueueText` / `QueueRaw`, lalu dikonsumsi bot thread.

### Callback dan Hook

- `AddCallback(name, event, fn)` — daftarkan callback bernama.
- `AddHook(event, name, fn)` — daftarkan hook untuk event (`OnPacket`, `OnVarlist`, `OnRender`, `OnJoinWorld`, `OnUpdate`, `OnRawPacket`, `OnIncomingRawPacket`).
- `RemoveCallback` / `RemoveCallbacks` — hapus callback.
- `runThread(fn)` — thread Lua tambahan; `killThread`, `killAllThreads`, `getThreadsID`.

### Penghentian

- `stopBotLua()` mengeset `luaStopRequested`.
- Count hook Lua memeriksa flag tersebut dan membatalkan script.
- `sleep(ms)` mengeluarkan hasil sementara sambil memompa `BotLuaPump` agar callback tetap jalan.

## 8. Persistensi dan Aset

| File | Lokasi | Isi |
|---|---|---|
| `bot.json` | `<filesDir>/bot.json` | Daftar bot, identitas, automation, Lua script |
| `live_snapshot.json` | `<filesDir>/live_snapshot.json` | Mirror snapshot untuk debug |
| `items.dat` | `<filesDir>/items.dat` | Disalin dari `assets/items.dat` saat start |
| APK | `app/build/outputs/apk/debug/` | Hasil build |

`bot.json` memakai format flat-key JSON (`mini_json.hpp`). Key yang sudah ada tidak boleh di-rename karena data pengguna lama bergantung padanya.

## 9. Panduan Pengembangan Singkat

### Menambah Opsi Automation

1. Tambah field + default di `BotAutomationConfig` (`multibot_manager.hpp`).
2. Tambah key di `AutomationToJson` dan `AutomationFromJson` (`jni_bridge.cpp`).
3. Tambah simpan/baca di `bot_store.cpp`.
4. Tambah field, `fromJson`, `toJson` di `AutomationConfig.java`.
5. Tambah UI di `AutomationScreen.java`; edit `draft` lalu panggil `push()`.
6. Implementasi di tick `RunConnectedChain` (`bot_engine.cpp`).

### Menambah Fungsi Lua

1. Tulis `BotLuaXxx` di `bot_engine.cpp`.
2. Registrasi di `RegisterBotLua` dengan alias camelCase/PascalCase.
3. Aksi keluar lewat queue runtime; jangan mengakses ENet dari thread Lua.

### Menambah File C++

Tambahkan source ke `add_library(deepest SHARED ...)` di `app/src/main/cpp/CMakeLists.txt`, lalu rebuild.

### Menambah Field Snapshot

Tambahkan di `BuildSnapshot` (salin di bawah lock, escape string) → parse di `Snapshot.java` → tampilkan di screen.

Detail build: [BUILD.md](BUILD.md)  
Detail API Lua: [LUA_API.md](LUA_API.md)
