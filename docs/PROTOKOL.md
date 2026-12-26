# Protokol & Catatan Kompatibilitas

Dokumen ini merangkum wire protocol, alur login, parsing world, dan keputusan kompatibilitas yang dipakai engine Deepest.

## 1. Konstanta Protokol

Sumber: `app/src/main/cpp/gt_protocol.hpp`.

| Konstanta | Nilai |
|---|---|
| `kGameVersion` | `"5.63"` |
| `kProtocol` | `229` |
| `kFHash` | `-716928004` |
| `kGamePacketSize` | `56` byte |
| `kFlagExtended` | `0x00000008` |
| `kMsgServerHello` | `1` |
| `kMsgText` | `2` |
| `kMsgGameMessage` | `3` |
| `kMsgGamePacket` | `4` |
| `kMsgTrack` | `6` |
| `kMsgClientLogRequest` | `7` |

Konstanta ini dapat berubah saat game update. Jika login/koneksi gagal setelah update, periksa nilai di atas dan alur di `gt_login.cpp` / `gt_protocol.cpp`.

## 2. Identitas Default

`gt_protocol.hpp` mendefinisikan identitas perangkat default:

- `kDefaultRid`, `kDefaultMac`, `kDefaultWk`, `kDefaultHash`, `kDefaultHash2`
- `kDefaultFz`, `kDefaultZf`, `kDefaultPlatformId`, `kDefaultCountry`

Bot mode Custom dapat memakai identitas sendiri dengan format:

```text
email|MAC|RID|WK|hash|platform|LToken
```

Mode GrowID memakai username/password; mode Google memakai token/token record.

## 3. ENet dan Framing Pesan

- Transport: UDP via ENet (`third_party/enet`, sumber `github.com/northXD`).
- Setelah handshake ENet, pertukaran dimulai dengan `ServerHello`.
- `Text` dan `GameMessage` membawa payload string; `GameUpdate` membawa `GameUpdatePacket`.
- `GameUpdatePacket` 56 byte, field utama: `packetType`, `objectType`, `jumpCount`, `animationType`, `netId`, `targetNetId`, `flags`, `floatVariable`, `value`, vektor float, `intX`, `intY`, `extraData`.
- Jika flag `kFlagExtended` aktif, `extraData` menyusul setelah header 56 byte.
- `MakeTextPacket`, `MakeGameMessagePacket`, `MakeGamePacket` membangun payload keluar.
- `IncomingPacket::Parse` mem-parse payload masuk.

`GameUpdatePacket` di C++ memakai nama field camelCase, misalnya `floatVariable`, `intX`, `intY`, `extraData`.

## 4. Tipe Game Packet

`GamePacketType` memakai nama PascalCase (bukan konstanta `PACKET_*`):

| Nilai | Nama |
|---|---|
| `0x00` | `State` |
| `0x01` | `CallFunction` |
| `0x02` | `UpdateStatus` |
| `0x03` | `TileChangeRequest` |
| `0x04` | `SendMapData` |
| `0x05` | `SendTileUpdateData` |
| `0x06` | `SendTileUpdateDataMultiple` |
| `0x07` | `TileActivateRequest` |
| `0x08` | `TileApplyDamage` |
| `0x09` | `SendInventoryState` |
| `0x0A` | `ItemActivateRequest` |
| `0x0B` | `ItemActivateObjectRequest` |
| `0x0C` | `SendTileTreeState` |
| `0x0D` | `ModifyItemInventory` |
| `0x0E` | `ItemChangeObject` |
| `0x0F` | `SendLock` |
| `0x10` | `SendItemDatabaseData` |
| `0x11` | `SendParticleEffect` |
| `0x12` | `SetIconState` |
| `0x13` | `ItemEffect` |
| `0x14` | `SetCharacterState` |
| `0x15` | `PingReply` |
| `0x16` | `PingRequest` |
| `0x17` | `GotPunched` |
| `0x18` | `AppCheckResponse` |
| `0x19` | `AppIntegrityFail` |
| `0x1A` | `Disconnect` |
| `0x1B` | `BattleJoin` |
| `0x1C` | `BattleEvent` |
| `0x1D` | `UseDoor` |
| `0x1E` | `SendParental` |
| `0x1F` | `GoneFishin` |
| `0x20` | `Steam` |
| `0x21` | `PetBattle` |
| `0x22` | `Npc` |
| `0x23` | `Special` |
| `0x24` | `SendParticleEffectV2` |
| `0x25` | `ActiveArrowToItem` |
| `0x26` | `SelectTileIndex` |
| `0x27` | `SendPlayerTributeData` |
| `0x28` | `FtueSetItemToQuickInventory` |
| `0x29` | `PveNpc` |
| `0x2A` | `PvpCardBattle` |
| `0x2B` | `PveApplyPlayerDamage` |
| `0x2C` | `PveNpcPositionUpdate` |
| `0x2D` | `SetExtraMods` |
| `0x2E` | `OnStepOnTileMod` |

`ENetPacketFlags`, `VariantList`, dan `Variant` tersedia di `gt_protocol.*`.

## 5. Alur Login dan Koneksi

```text
Bot thread
  -> FetchServerData()          # daftar server
  -> ParseTokenInput()          # token Google / GrowID / custom identity
  -> LoginAndFetchToken()       # login + token sesi
  -> RunConnectedChain()
       -> koneksi ENet
       -> ServerHello
       -> gateway / redirect packet
       -> ulangi redirect hingga maksimal 6 leg
       -> SendJoinRequest(targetWorld)
       -> packet loop + automation
```

- `BuildGatewayPacket` dan `BuildRedirectPacket` ada di `gt_login.cpp`.
- Redirect chain dibatasi **6 leg**.
- Auto-reconnect aktif secara default (`autoReconnect = true`), kecuali bot dihentikan, login ditolak, `autoDisconnect`, atau auto-reconnect dimatikan.
- Setelah masuk world, bot mengirim ping reply untuk `PingRequest` dan memperbarui state.

## 6. Parsing World

### Map Awal

`SendMapData` → `ParseMapData`:

- `tiles` (foreground), `tileBg` (background)
- `worldWidth`, `worldHeight`, `worldVersion`
- tile extra (`tileExtras`)

### Update Tile

Handler untuk `SendTileUpdateData`, `SendTileUpdateDataMultiple`, `TileChangeRequest` memperbarui tile dan menghapus/menyegarkan extra jika item berubah.

### Flag Tile

Flag tile disimpan sebagai bitmask. Yang penting:

- `water` = bit `0x0400`
- `fire` = bit `0x1000`
- `ready` = bit `0x40` (penanda internal dari seed extra; **overload bit internal**)

> Jangan mengubah arti bit `0x40` tanpa menyesuaikan parser seed, snapshot, dan Lua `getTile`/`checkTile`/`getExtraTile`.

`BotTileFlags` menguraikan:

```text
locked, area, flipped, enabled, isPublic, silenced, water, glue, burn,
painted, tileExtra, wasSpliced, willSpawnSeedToo, seed, red, green, blue
```

### Tile Extra

`ReadTileString` + `ParseTileExtraInfo` membaca extra untuk:

- **Door** — label, flags, dll.
- **Sign** — teks label.
- **Lock** — owner, admin list, flags.
- **Seed** — growth, progress, ready, fruit count, last update.

Untuk jenis lain, `type` tetap disimpan. `getExtraTile(x, y)` mengembalikan data ini ke Lua, dan `tileLabel(x, y)` mengembalikan labelnya.

### Inventory

Ditangani dari `SendInventoryState`, `ModifyItemInventory`, dan `ItemChangeObject`. Inventory disimpan sebagai map `itemId -> count`.

### Pemain / NetAvatar

Ditangani dari `OnSpawn`, `OnSetPos`, `State`, `SetCharacterState`, `OnSetBux`.

Field yang sudah di-parse:

- Posisi, nama, world, country, gems, userId, flags, flags2
- Ukuran, arah hadap, ping
- Kosmetik: hair, shirt, pants, feet, face, hand, back, mask, necklace
- `skinColor`, `clothing` (dari `OnSpawn`)

Field yang **masih placeholder** (belum ada parser):

- `quickSlot`, `backpackSlot`, `selectedItem`, `punchId`, `gemsCollected`

Field ini tetap ada di `BotPlayerInfo` dan tabel NetAvatar Lua demi kompatibilitas API, tetapi nilainya nol/kosong.

`OnSpawn` parsing clothing/skinColor bersifat eksperimental dan belum diverifikasi penuh terhadap semua format packet.

### NPC

- Struct `BotNpcInfo` dan Lua `getNpc` tersedia.
- Enum `GamePacketType::Npc = 0x22` ada.
- **Belum ada handler packet NPC yang lengkap**, jadi daftar NPC bisa kosong.
- `getNPCList` tidak diregistrasi; `getAccesslist` dan `getGhost` adalah stub tabel kosong.

## 7. VariantList

`VariantList` dapat berisi tipe: `Float`, `String`, `Vec2`, `Vec3`, `Unsigned`, `Signed`. Dipakai untuk payload berstruktur seperti inventory dan event. Helper: `Deserialize`, `Get`, `ArgString`, `ArgInt`.

## 8. Catatan Kompatibilitas

Keputusan yang diambil setelah audit terhadap referensi komunitas (Growlauncher, PowerKuy/Growpai, GENTA, nxrth, DeepInternal):

1. **Pertahankan nama field & alias Lua** — script dan data pengguna lama bergantung padanya.
2. **Jangan isi field placeholder dengan parser spekulatif** — `quickSlot`, `backpackSlot`, `selectedItem`, `punchId`, `gemsCollected` dibiarkan apa adanya sampai format packet terverifikasi.
3. **Jangan tambah `getNPCList`** — hanya `getNpc` yang tersedia; `getGhost` tetap stub.
4. **Perbedaan struktur referensi** — struct NetAvatar di referensi seperti Growlauncher (`current/target`, `equip/effect`, `punchID`) berbeda dengan struktur internal Deepest (`posX/posY`, field kosmetik datar, `punchId`). Jangan menyamakan tanpa menyesuaikan seluruh parser dan Lua.
5. **Snapshot JSON dan `bot.json`** — key tidak boleh di-rename/dihapus.
6. **Debug log** — `debugMask` mengaktifkan log verbose; gunakan untuk memeriksa packet yang tidak dikenal.

## 9. Menambah / Memperbaiki Handler

1. Tambah/ubah tipe di `GamePacketType` dan parsing di `gt_protocol.cpp`.
2. Tangani packet di packet loop `bot_engine.cpp` (dekat handler `State`, `SendInventoryState`, dll).
3. Perbarui state `BotRuntime` di bawah lock.
4. Ekspos ke snapshot (`BuildSnapshot` di `jni_bridge.cpp` + `Snapshot.java`) jika perlu UI.
5. Ekspos ke Lua (`BotLuaXxx` + registrasi di `RegisterBotLua`).
6. Uji dengan `adb logcat -s Deepest` dan DebugScreen.

Referensi implementasi: `gt_protocol.hpp/.cpp`, `gt_login.cpp`, `bot_engine.cpp`.
