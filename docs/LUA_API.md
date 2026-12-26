# Lua API

Deepest menanamkan **Lua 5.4** untuk scripting per bot. Script berjalan di thread Lua terpisah dari bot thread. Semua aksi jaringan dikirim melalui queue ke bot thread; script **tidak boleh** mengakses ENet langsung.

## 1. Menjalankan Script

- Tab **Executor** di UI, atau `setBotLuaScript` untuk menyimpan script dan `runBotLua` untuk menjalankan.
- `stopBotLua` menghentikan script.
- Satu script berjalan per bot; thread tambahan dapat dibuat dengan `runThread`.
- Library standar Lua 5.4 tersedia (`luaL_openlibs`): `string`, `table`, `math`, `os`, `io`, `coroutine`, dll. Gunakan `io`/`os` dengan hati-hati di Android.

## 2. Aturan Penting

| Aturan | Alasan |
|---|---|
| Gunakan `log(...)` / `print(...)` untuk output ke log bot | Output terlihat di tab Logs |
| Gunakan `sleep(ms)` untuk menunggu | `sleep` tetap memompa callback; `ms` dibatasi 10000 |
| Aksi kirim data lewat `sendText`, `sendPacket`, `sendPacketRaw`, `sendVarlist` | Di-queue ke bot thread |
| Cek stop otomatis | Hook Lua membatalkan script saat `stopBotLua` |
| Jangan blokir terlalu lama | Thread Lua milik bot; loop panjang memperlambat event |

## 3. Struktur Data

### 3.1 NetAvatar (`getLocal`, `getPlayers`, `getPlayerByNetID`)

| Field | Tipe | Keterangan |
|---|---|---|
| `name`, `world`, `country` | string | Identitas pemain |
| `netid` / `netId` | integer | Network ID |
| `userid` / `userID` | integer | User ID |
| `gems`, `ping` | integer | Gems dan ping |
| `pos_x`, `pos_y` | number | Posisi dunia (tile unit, float) |
| `tile_x`, `tile_y` | integer | Posisi tile (floor) |
| `x`, `y` | number | Alias posisi |
| `pos` | table `{x, y}` | Posisi tile |
| `size_x`, `size_y` | number | Ukuran avatar |
| `facing_left` / `facing` | boolean | Arah hadap |
| `flags`, `flags2` | integer | Flag avatar |
| `hair`, `shirt`, `pants`, `feet`, `face`, `hand`, `back`, `mask`, `necklace` | integer | Item kosmetik |
| `skinColor` | table `{x, y, z, w}` | Warna kulit |
| `quickSlot` | table `{x, y, z, w}` | **Placeholder** (belum diisi parser) |
| `backpackSlot`, `selectedItem` | integer | **Placeholder** |
| `punchId`, `gemsCollected` | integer | **Placeholder** |

`getLocal()` mengembalikan avatar bot sendiri (nama, gems, ping, posisi); `getPlayers()` mengembalikan array semua pemain yang diketahui; `getPlayerByNetID(netid)` mengembalikan satu pemain atau `nil`.

### 3.2 Tile (`getTile`, `getTiles`, `checkTile`)

| Field | Tipe | Keterangan |
|---|---|---|
| `fg` / `foreground` / `item` | integer | Item ID foreground |
| `bg` / `background` | integer | Item ID background |
| `x`, `y`, `pos_x`, `pos_y` | integer | Koordinat tile |
| `pos` | table `{x, y}` | Koordinat tile |
| `flags` | integer | Bit flag tile |
| `water`, `fire`, `ready` | boolean | Status dari flag (`ready` = bit `0x40`) |
| `isCollideable`, `collisionType` | boolean, integer | Dari `ItemDb` |
| `getFlags()` | function | Mengembalikan tabel flag tile |

`getTile(x, y)` mengembalikan tabel tile; `getTile()` tanpa argumen mengembalikan array ID foreground seluruh world. `getTiles()` mengembalikan semua tile non-kosong. `checkTile(x, y)` mengembalikan `nil` jika di luar world; jika valid berisi field di atas ditambah `foreground`, `background`, `parent`, `flag`, `flags`, `label` (string kosong), dan `getFlags()`.

### 3.3 Tile Extra (`getExtraTile`, `tileLabel`)

`getExtraTile(x, y)` mengembalikan tabel:

| Field | Keterangan |
|---|---|
| `x`, `y`, `valid` | Koordinat dan status valid |
| `type` | Jenis extra (Door, Sign, Lock, Seed, dll) |
| `flags`, `ready` | Flag dan status siap |
| `progress`, `growth` | Progres pertumbuhan (seed) |
| `owner`, `volume`, `lastUpdate`, `fruitCount` | Metadata extra |
| `label` | Teks pada Sign/Door/Lock |
| `adminList` | Map admin untuk Lock |
| `padding1` | Data tambahan |

`tileLabel(x, y)` mengembalikan string label tile.

### 3.4 Inventory (`getInventory`, `getItemCount`)

`getInventory()` mengembalikan array item:

```lua
{ id = 123, count = 5, amount = 5, slot = 0 }
```

`getItemCount(id)` mengembalikan jumlah item.

### 3.5 Object / Drop (`getObjects`, `getWorldObject`)

`getObjects()` mengembalikan array drop:

```lua
{ id = 123, oid = 456, pos_x = 10, pos_y = 5, count = 1, amount = 1, flags = 0, pos = {x=10, y=5} }
```

`getWorldObject` mengembalikan `oid`, `id`, `amount`, `flags`, `pos`.

### 3.6 NPC (`getNpc`)

`getNpc()` mengembalikan array NPC dengan field: `id`, `type`, `lastUpdate`, `velocity`, `currentX`, `currentY`, `targetX`, `targetY`.

> Catatan: packet NPC belum di-handle lengkap, jadi tabel ini bisa kosong. `getNPCList` tidak tersedia; `getGhost`/`GetGhost` mengembalikan tabel kosong (stub).

### 3.7 Item Info

| Fungsi | Hasil |
|---|---|
| `getItemByID(id)` | Tabel info lengkap item (lihat di bawah) atau `nil` |
| `getItemByName(name)` | ID item pertama yang cocok |
| `itemName(id)` | Nama item |
| `itemId(name)` | ID item |
| `itemSearch(query)` | Hasil pencarian item |
| `getItemInfo(id)` | Info ringkas: `id`, `name`, `description`, `item_type`, `type`, `growth`, `growTime`, `rarity`, `size`, `maxAmount`, `collisionType`, `collisionName`, `material`, `visualEffect`, `texture`, `texture_2` (placeholder), `flags`, `texturePos{x,y}`, `clothType`, `blockType`, `actionType`, `hitSoundType` (placeholder `0`) |
| `isSolid(id)` | Boolean apakah item solid |

`getItemByID` juga menyertakan field seperti `typeName`, `materialName`, `textureHash`, `cookingTime`, `coordX`, `coordY`, `textureType`, `stripey`, `health`, `resetTime`, `clothingType`, `clothingName`, `extraFile`, `animationTime`, `ingredient`, `fxFlag`, `consumable`, `clothes`, `foreground`, `growth`.

## 4. Daftar Fungsi

Nama fungsi tersedia dalam camelCase dan PascalCase (contoh `getTile` / `GetTile`). Daftar berikut memakai nama utama.

### 4.1 Log & UI

| Fungsi | Keterangan |
|---|---|
| `print`, `printT` / `Log`, `log`, `doLog`, `logToConsole`, `botLog` | Tulis ke log bot |
| `toast`, `doToast` | Toast (dicatat ke log bot) |
| `MessageBox(title, content)` / `messageBox` | Tampilkan pesan (dicatat ke log bot) |
| `getCachePath()` | Path cache aplikasi |

### 4.2 Networking & Aksi

| Fungsi | Keterangan |
|---|---|
| `sendText(text)` / `sendPacket(text)` | Kirim text packet (di-queue) |
| `sendPacketRaw(table)` | Kirim `GameUpdatePacket` mentah |
| `sendVariant(table)` / `sendVarlist` | Kirim VariantList |
| `say(text)` | Kirim chat |
| `warpTo(world)` / `botWarp` | Warp ke world |
| `dropItem(id, count)` | Buang item |
| `trashItem(id, count)` | Hapus item |
| `respawn()` | Respawn |
| `requestCollect(oid)` | Minta collect object |
| `requestTileChange(x, y, item)` / `TileChangeRequest` | Kirim TileChangeRequest |
| `entranceCheck()` | Cek entrance |
| `acceptAccess()` | Terima akses (pending dialog) |

### 4.3 Posisi & Kamera

| Fungsi | Keterangan |
|---|---|
| `getPos()` | Dua nilai: posisi X, Y (tile unit) |
| `getScreenSize()` | Ukuran layar |
| `getCamera()` / `setCamera(...)` | Ambil / atur kamera |
| `worldToScreen(x, y)` | Konversi posisi world ke layar |
| `getTouchAtWorldPos`, `getTouchAtScreenPos` | Ambil touch pada posisi |

### 4.4 World & Tile

| Fungsi | Keterangan |
|---|---|
| `getWorld()` | Info world |
| `getTile`, `getTiles`, `checkTile` | Lihat data tile |
| `getExtraTile`, `tileLabel` | Lihat tile extra & label |
| `setTile(x, y, id)` | Ubah tile lokal (sisi klien) |
| `scanWorld()` | Scan world |
| `findItem(id)` | Cari item di world |
| `arrowToItem(oid)` | Arahkan panah ke object |
| `exportWorld()` | Export data world |
| `isSolid(id)` | Cek solid item |

### 4.5 Pemain, Object, NPC, Inventory

| Fungsi | Keterangan |
|---|---|
| `getPlayerlist` / `getPlayers` / `GetPlayers` | Semua pemain |
| `getPlayerByNetID(netid)` | Pemain berdasarkan net ID |
| `getPlayerNameByNetId(netid)` | Nama pemain berdasarkan net ID |
| `getObjects` / `GetObjects` | Semua drop |
| `getWorldObject` | Drop (format ringkas) |
| `getNpc` | Daftar NPC |
| `getInventory` | Inventory |
| `getItemCount(id)` | Jumlah item |
| `getAccesslist` | Tabel kosong (stub) |
| `getGhost` / `GetGhost` | Tabel kosong (stub) |
| `getPing` | Ping bot |
| `getBotCount` | Jumlah bot |
| `getBotInfo` / `getInfo` | Info bot |

### 4.6 Pathfinding

| Fungsi | Keterangan |
|---|---|
| `PathFind(x, y)` / `pathFind` / `FindPath` / `findPath` | Cari path ke tile target dan minta bot bergerak; mengembalikan array `{x, y}` |
| `CheckPath(x, y)` / `checkPath` | Cek apakah path ke target ada (boolean) |

### 4.7 Callback & Hook

| Fungsi | Keterangan |
|---|---|
| `AddCallback(name, event, fn)` / `addCallback` | Daftarkan callback bernama untuk event |
| `AddHook(event, name, fn)` / `addHook` | Daftarkan hook; `name` opsional (default = event) |
| `RemoveCallback(name)` / `RemoveHook` / `removeHook` | Hapus callback berdasarkan nama |
| `RemoveCallbacks()` / `removeCallbacks` | Hapus semua callback |
| `onPacket(fn)` / `ChangeHook` | Hook packet (legacy) |

Event yang dikenali: `OnPacket` / `OnTextPacket`, `OnVarlist`, `OnRender`, `OnJoinWorld`, `OnUpdate`, `OnRawPacket`, `OnIncomingRawPacket`.

Contoh:

```lua
addHook("OnJoinWorld", "join", function(world)
    log("Join world: " .. tostring(world))
end)

addCallback("chat", "OnPacket", function(pkt)
    if pkt.type == 2 then
        log("Text: " .. tostring(pkt.text))
    end
end)

addHook("OnUpdate", "tick", function()
    -- dipanggil berkala
end)
```

### 4.8 Thread

| Fungsi | Keterangan |
|---|---|
| `runThread(fn)` / `RunThread` | Jalankan fungsi di thread Lua baru; mengembalikan ID |
| `killThread(id)` | Hentikan thread |
| `killAllThreads()` / `killAllThread` | Hentikan semua thread |
| `getThreadsID()` | Daftar ID thread aktif |

Contoh:

```lua
runThread(function()
    while true do
        log("thread jalan")
        sleep(1000)
    end
end)
```

### 4.9 HTTP, Webhook, Proxy

| Fungsi | Keterangan |
|---|---|
| `makeRequest(url, method?, body?)` | HTTP request; mengembalikan `{status, body}` atau `nil` jika gagal |
| `sendWebhook(url, content)` | POST JSON `{"content": ...}`; boolean sukses |
| `SendWebhook(url, rawJson)` | POST body mentah; boolean sukses |
| `setProxy(proxy)` | Atur proxy HTTP global (string; `nil`/kosong untuk menghapus) |
| `getProxy()` | Ambil proxy global atau `nil` |

Contoh:

```lua
local res = makeRequest("https://example.com/api", "GET")
if res then log("status=" .. res.status) end

sendWebhook("https://discord.com/api/webhooks/xxx/yyy", "Halo dari Deepest!")
```

### 4.10 Identitas Perangkat

| Fungsi | Keterangan |
|---|---|
| `getMac`, `setMac`, `randomMac` | MAC address identitas |
| `getGid`, `setGid`, `randomGid` | GID |
| `getRid`, `setRid`, `randomRid` | RID |

### 4.11 Utilitas

| Fungsi | Keterangan |
|---|---|
| `sleep(ms)` | Tidur sambil memompa callback (maks 10000 ms) |
| `hash32(str)` / `hash64(str)` | Hash string |
| `getCurrentTimeInternal()` | Waktu internal |
| `toggleCheat(name, on?)` | Toggle cheat internal |
| `getCheat(name)` | Status cheat |
| `cantTakeGems(on)` | Set flag anti-take gems |
| `cantTakeItem(on)` | Set flag anti-take item |
| `EditToggle(...)` | Toggle edit internal |

Stub yang mengembalikan `nil`: `getDiscordID`, `getSignal`.

## 5. Contoh Script

### 5.1 Info Bot

```lua
local me = getLocal()
local world = getWorld()
log(string.format("Bot=%s world=%s tile=(%d,%d) gems=%d ping=%d",
    tostring(me.name), tostring(me.world), me.tile_x, me.tile_y, me.gems, me.ping))
```

### 5.2 Cari Tile dan Jalan ke Sana

```lua
for _, t in pairs(getTiles()) do
    if t.fg == 1234 then
        log(string.format("Ketemu di %d,%d", t.x, t.y))
        pathFind(t.x, t.y)
        break
    end
end
```

### 5.3 Auto Collect Object Terdekat

```lua
addHook("OnUpdate", "collector", function()
    local me = getLocal()
    for _, o in pairs(getObjects()) do
        local d = math.abs(o.pos.x - me.tile_x) + math.abs(o.pos.y - me.tile_y)
        if d <= 1 then
            requestCollect(o.oid)
            break
        end
    end
end)
```

### 5.4 Loop dengan Stop Aman

```lua
runThread(function()
    while true do
        log("tick")
        sleep(2000)  -- otomatis berhenti saat stopBotLua
    end
end)
```

## 6. Catatan Kompatibilitas

- Nama global dan alias tidak boleh dihapus/di-rename; script pengguna lama bergantung padanya.
- Callback disimpan di registry Lua (`DeepInternalCallbacks`) dan dipompa oleh bot thread/Lua thread.
- `sendRaw`/`sendPacketRaw` menerima tabel field `GameUpdatePacket` (lihat `BotLuaParseGamePacketTable` di `bot_engine.cpp`).
- Thread Lua tambahan memakai state Lua baru dan `RegisterBotLua`, dengan hook stop sendiri.

Lihat implementasi lengkap: `RegisterBotLua` di `app/src/main/cpp/bot_engine.cpp`.
