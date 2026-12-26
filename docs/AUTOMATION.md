# Automation

Semua opsi automation berasal dari `BotAutomationConfig` (`app/src/main/cpp/multibot_manager.hpp`) dan dicerminkan di `AutomationConfig.java`. UI mengedit salinan `draft` lalu mengirim **diff** ke native melalui `patchBotAutomation`, sehingga perubahan dari sumber lain tidak tertimpa.

Tab **Automation** memiliki modul: `Rotation`, `PNB`, `Move`, `BF ID`, `Spam`. Opsi lain tetap tersedia di konfigurasi bot/JSON dan dipakai engine.

## 1. Identitas Bot (Bukan Automation)

| Field | Keterangan |
|---|---|
| `name` | Nama tampilan bot di UI |
| `loginMode` | `google`, `growid`, atau custom |
| `token` | Token Google / token record |
| `username`, `password` | Kredensial GrowID |
| `targetWorld` | World tujuan setelah login |
| `luaScript` | Script Lua yang disimpan untuk bot |

`setBotConfig` mengabaikan perubahan selama bot sedang berjalan. Hentikan bot dulu sebelum mengubah identitas.

## 2. Auto Farm dan Collect

| Field | Default | Keterangan |
|---|---|---|
| `autoFarm` | `false` | Aktifkan auto farm |
| `autoCollect` | `false` | Aktifkan auto collect drop |
| `antiTakeGems` | `false` | Cegah pengambilan gems otomatis |
| `fastDice` | `false` | Mode dadu cepat |
| `fishing` | `false` | Alias lama untuk fishing |
| `pathFinder` | `false` | Gunakan pathfinding saat bergerak |
| `put` | `true` | Taruh/plant item |
| `breakBlocks` | `true` | Hancurkan block |
| `collect` | `true` | Ambil drop |
| `itemId` | `2` | ID item yang dipakai untuk farm |
| `punchDelayMs` | `450` | Jeda pukul (ms) |
| `placeDelayMs` | `400` | Jeda taruh (ms) |
| `collectRadius` | `10` | Radius tile untuk auto collect |
| `collectDelayMs` | `100` | Jeda antar collect (ms) |
| `box[25]` | semua `false` | Grid 5×5 area farm yang dipilih |

## 3. Rotation Farming

Rotation adalah modul farming berputar: harvest → plant → pindah world/storage sesuai konfigurasi.

| Field | Default | Keterangan |
|---|---|---|
| `rotationEnabled` | `false` | Aktifkan rotation |
| `rotationIntervalSec` | `60` | Interval siklus (detik) |
| `rotationMode` | `1` | Mode rotation |
| `rotationWorld` | kosong | World utama (`nama\|id`) |
| `rotationStorageWorld` | kosong | World penyimpanan |
| `rotationStorageWorldSeed` | kosong | World storage seed |
| `rotationStorageWorldPack` | kosong | World storage pack |
| `rotationBlockId` | `2` | ID block yang ditanam/dihancurkan |
| `rotationSeedId` | `3` | ID seed |
| `rotationHits` | `3` | Jumlah pukulan per block |
| `rotationPlaceDelayMs` | `200` | Jeda taruh |
| `rotationBreakDelayMs` | `200` | Jeda hancurkan |
| `rotationFloatDelayMs` | `500` | Jeda saat block float |
| `rotationStaticDelayMs` | `100` | Jeda saat block static |
| `rotationPnbDelayMs` | `100` | Jeda aksi PNB |
| `rotationPlantDelayMs` | `120` | Jeda plant |
| `rotationHarvestDelayMs` | `150` | Jeda harvest |
| `rotationWidth` | `1` | Lebar area scan |
| `rotationDirection` | `0` | Arah scan |
| `rotationHoldLimit` | `150` | Batas hold |
| `rotationSeedThreshold` | `40` | Ambang jumlah seed |
| `rotationDropWTW` | `false` | Drop waste-to-world |
| `rotationDropTileId` | `340` | Tile ID untuk drop WTW |
| `rotationDoorBlockId` | `12` | Block ID pintu |
| `rotationDoorDelayMs` | `1000` | Jeda saat lewat pintu |
| `rotationToDrop` | `5` | Ambang untuk drop |
| `rotationToGet` | `100` | Ambang untuk ambil |

UI Rotation mengatur `rotationSeedId`; saat diubah, UI juga menyesuaikan `rotationBlockId = seedId - 1` dan beberapa default (hold limit, threshold, width, direction) agar konsisten.

## 4. Modul Lain

### Fishing

| Field | Default | Keterangan |
|---|---|---|
| `fishingEnabled` | `false` | Aktifkan auto fishing |
| `fishingCastDelayMs` | `1200` | Jeda cast |
| `fishingReelDelayMs` | `350` | Jeda reel |

### Chemystech

| Field | Default | Keterangan |
|---|---|---|
| `chemystechEnabled` | `false` | Aktifkan chemystech |
| `chemystechStepDelayMs` | `500` | Jeda per langkah |
| `chemystechMaxRounds` | `5` | Maksimum round |

### Wolf

| Field | Default | Keterangan |
|---|---|---|
| `wolfEnabled` | `false` | Aktifkan auto wolf |
| `wolfAttackDelayMs` | `400` | Jeda serang |
| `wolfSearchRadius` | `8` | Radius pencarian |

### Spam

| Field | Default | Keterangan |
|---|---|---|
| `spamEnabled` | `false` | Aktifkan spam chat |
| `spamDelayMs` | `1500` | Jeda antar pesan |
| `spamText1`..`spamText4` | kosong | Teks spam; kosong = dilewati |

### BF ID

| Field | Default | Keterangan |
|---|---|---|
| `bfIdEnabled` | `false` | Aktifkan brute-force ID |
| `bfIdWorld` | kosong | World target |
| `bfIdWebhook` | kosong | Webhook untuk hasil |
| `bfIdWordlist` | kosong | Wordlist ID |

### Move

| Field | Default | Keterangan |
|---|---|---|
| `moveEnabled` | `false` | Aktifkan auto move |
| `moveTargetX`, `moveTargetY` | `0` | Tile target |
| `moveStepDelayMs` | `150` | Jeda per langkah |

Bot berjalan ke tile target menggunakan pathfinder. Move nonaktif saat Rotation atau BF ID aktif.

## 5. Keamanan Sesi dan World

| Field | Default | Keterangan |
|---|---|---|
| `autoDisconnect` | `false` | Putuskan koneksi otomatis saat kondisi tertentu |
| `autoDisconnectWhenMods` | `true` | Termasuk saat moderator terdeteksi |
| `autoAcceptAccess` | `false` | Terima permintaan akses otomatis |
| `autoLeave` | `false` | Keluar world otomatis |
| `autoReconnect` | `true` | Sambung ulang otomatis setelah disconnect |
| `debugMask` | `0` | Bitmask kategori debug log |

## 6. Diff Automation

UI tidak mengirim seluruh konfigurasi. Alur:

1. `AutomationScreen` menyalin `draft` dari bot terpilih.
2. Setiap perubahan widget mengubah `draft`.
3. `push()` memanggil `patchAutomationDiff(idx, baseDraft, draft)`.
4. Native hanya menerapkan field yang berubah.

Dengan begitu, perubahan yang dilakukan Lua, database, atau layar lain tidak tertimpa draft lama.

## 7. Catatan Perilaku

- Automation dijalankan di tick bot thread setelah world siap; bergantung pada `hasPos` dan status world.
- Field yang belum diimplementasikan tetap disimpan agar kompatibel dengan konfigurasi lama.
- Jangan mengubah nama key JSON atau `bot.json`; data pengguna lama bergantung padanya.
- Untuk menambah opsi baru, ikuti resep di [ARSITEKTUR.md](ARSITEKTUR.md#menambah-opsi-automation).

Referensi field lengkap: `app/src/main/cpp/multibot_manager.hpp` (`BotAutomationConfig`) dan `app/src/main/java/com/deepest/app/AutomationConfig.java`.
