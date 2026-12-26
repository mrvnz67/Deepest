# Troubleshooting

Panduan masalah umum saat build, install, login, koneksi, automation, dan Lua.

## 1. Build

| Gejala | Penyebab | Solusi |
|---|---|---|
| `InternalProblems ... removed in Gradle 9.6.0` | Gradle 9.x | Gunakan Gradle 8.13 |
| `SDK location not found` | `ANDROID_HOME` / `local.properties` tidak ada | Set `ANDROID_HOME` atau buat `local.properties` berisi `sdk.dir=...` |
| `NDK not found` / `CMake not found` | Komponen SDK belum terpasang | Install NDK `27.0.12077973`, CMake `3.22.1` via SDK Manager |
| `undefined reference` saat link native | File `.cpp` belum masuk `CMakeLists.txt` | Tambahkan ke `add_library(deepest SHARED ...)`, lalu clean build |
| `compileDebugJavaWithJavac` gagal | JDK salah | `gradle.properties` harus menunjuk JBR JDK 21 |
| Perubahan CMake tidak terbaca | Cache `.cxx` lama | Hapus `app/.cxx` dan `app/build/intermediates/cxx`, rebuild |
| Build lambat / OOM | Build native dua ABI | Tutup proses lain; build satu ABI sementara jika perlu |

Perintah clean + build:

```powershell
& 'C:\Users\HYPE AMD\.gradle\wrapper\dists\gradle-8.13-bin\5xuhj0ry160q40clulazy9h7d\gradle-8.13\bin\gradle.bat' clean :app:assembleDebug --console=plain
```

## 2. Install

| Gejala | Penyebab | Solusi |
|---|---|---|
| `no devices/emulators found` | Perangkat tidak terdeteksi | Cek `adb devices`, izinkan USB debugging |
| `INSTALL_FAILED_NO_MATCHING_ABIS` | ABI perangkat tidak ada di APK | APK mendukung `arm64-v8a` dan `x86_64`; gunakan perangkat/emulator yang sesuai |
| `INSTALL_FAILED_UPDATE_INCOMPATIBLE` | Signature beda dari versi terpasang | Uninstall versi lama (`adb uninstall com.deepest.app`) lalu install ulang |
| `INSTALL_FAILED_USER_RESTRICTED` | Izin install diblokir | Aktifkan "Install via USB" / matikan verifikasi |

## 3. Login

| Gejala | Penyebab | Solusi |
|---|---|---|
| Status `Login rejected` | Token/kredensial salah atau kadaluarsa | Ambil token baru; cek username/password GrowID |
| Google login tidak menghasilkan token | URL/teks akhir tidak lengkap | Salin URL akhir setelah login atau seluruh teks halaman akhir |
| Login macet di server discovery | Koneksi jaringan / server berubah | Cek internet, proxy, dan log `adb logcat -s Deepest` |
| Semua bot gagal setelah game update | Konstanta protokol berubah | Periksa `kGameVersion`, `kProtocol`, `kFHash` di `gt_protocol.hpp` dan alur login di `gt_login.cpp` |
| `SetBotConfig` tidak berefek | Bot sedang berjalan | Hentikan bot dulu, edit, lalu start lagi |

## 4. Koneksi & Session

| Gejala | Penyebab | Solusi |
|---|---|---|
| Bot disconnect terus-menerus | Auto-reconnect aktif tetapi login/protokol gagal | Lihat log bot; cek error login vs koneksi |
| Bot tidak reconnect | `autoReconnect = false` atau dihentikan | Aktifkan auto-reconnect, start ulang bot |
| Bot keluar saat ada moderator | `autoDisconnect` + `autoDisconnectWhenMods` | Itu perilaku yang diinginkan; matikan jika tidak perlu |
| Sesi mati saat layar off | Battery optimization | Izinkan notifikasi, matikan optimasi baterai untuk aplikasi, pertahankan foreground service |
| Warp/move tidak jalan | World belum siap atau posisi belum diketahui | Tunggu `inWorld`, cek status `hasPos` dan pathfinding |

## 5. Automation

| Gejala | Penyebab | Solusi |
|---|---|---|
| Perubahan UI tidak tersimpan | Bot sedang berjalan / patch gagal | Hentikan bot; cek `bot.json` dan log |
| Rotation berhenti | Seed/block ID tidak konsisten | Set `rotationSeedId`; UI menyesuaikan `rotationBlockId = seedId - 1` |
| Move tidak aktif | Rotation atau BF ID aktif | Matikan modul lain |
| Auto collect tidak mengambil | Radius terlalu kecil / drop belum terdaftar | Perbesar `collectRadius`, cek `getObjects()` via Lua |
| Spam tidak mengirim | Teks kosong atau delay besar | Isi minimal `spamText1`, turunkan `spamDelayMs` |
| Lua `getNpc` kosong | Handler packet NPC belum lengkap | Diketahui; bukan bug konfigurasi |

## 6. Lua Executor

| Gejala | Penyebab | Solusi |
|---|---|---|
| Script error dan berhenti | Syntax/runtime error | Lihat tab Logs; pesan `Lua error: ...` |
| Script tidak berhenti | Loop tanpa `sleep` / `stopBotLua` belum dipanggil | Panggil stop; pastikan loop memakai `sleep` agar hook jalan |
| Callback tidak terpanggil | Nama event salah | Gunakan event resmi: `OnPacket`, `OnVarlist`, `OnJoinWorld`, `OnUpdate`, `OnRawPacket`, `OnIncomingRawPacket` |
| HTTP gagal | URL tidak valid / proxy / jaringan | Cek `makeRequest` mengembalikan `nil`, cek proxy global |
| `getTile` bernilai 0 | World belum ter-parse atau koordinat di luar world | Tunggu join world; cek `tile_x`, `tile_y` |
| `addCallback` tidak jalan | Event butuh pemompaan | Panggil `sleep` di loop script utama agar `BotLuaPump` berjalan |

## 7. Item DB & UI

| Gejala | Penyebab | Solusi |
|---|---|---|
| Pencarian item kosong | `items.dat` belum tersalin | Restart aplikasi; file disalin ke `<filesDir>/items.dat` saat start |
| Snapshot kosong / UI tidak update | JSON invalid | Cek `live_snapshot.json`; pastikan escaping string benar |
| Aplikasi crash saat membuka tab | Null/index di `refresh()` | Cek `adb logcat`; perbaiki guard di screen terkait |

## 8. Debugging Tools

```powershell
# Log native
adb logcat -s Deepest

# Lihat bot.json
adb shell run-as com.deepest.app cat files/bot.json

# Lihat snapshot terakhir
adb shell run-as com.deepest.app cat files/live_snapshot.json
```

Di aplikasi:

- **Bots → Logs** — log aktivitas per bot.
- **Bots → Debug** — debug log verbose; aktifkan lewat `debugMask`.
- **Lua Executor** — `log()` untuk output cepat.
- **Executor + getExtraTile/getObjects/getPlayers** — inspeksi state world.

## 9. Sebelum Melapor Bug

Sertakan:

1. Langkah reproduksi.
2. Versi APK (`versionName`) dan perangkat/Android.
3. Apakah build sukses (pesan error Gradle bila gagal).
4. Potongan `adb logcat -s Deepest` atau log bot.
5. Apakah masalah terjadi di bot tertentu atau semua bot.
