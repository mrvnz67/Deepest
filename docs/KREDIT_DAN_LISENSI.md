# Kredit, Atribusi & Lisensi

Deepest berdiri di atas library dan referensi komunitas. Dokumen ini mencatat sumber dan atribusinya secara transparan.

## 1. Library Pihak Ketiga

### ENet

- **Sumber:** [github.com/northXD](https://github.com/northXD)
- **Lokasi di project:** `app/src/main/cpp/third_party/enet`
- **Keterangan:** Library networking UDP untuk koneksi game. Versi ini di-vendor dan disertai file terkait SOCKS5 (`nxrth_socks5.h`, `nxrth_socks5_stub.c`).
- **Lisensi:** ENet dirilis di bawah lisensi MIT. Pertahankan header/lisensi asli pada file sumber.

### Lua 5.4

- **Sumber:** [lua.org](https://www.lua.org/)
- **Lokasi di project:** `app/src/main/cpp/third_party/lua54`
- **Keterangan:** Embedded scripting engine untuk Lua executor.
- **Lisensi:** MIT (lihat `third_party/lua54/README`).

### Android SDK, NDK, CMake

- **Sumber:** Google (Android SDK/NDK), Kitware (CMake)
- **Keterangan:** Toolchain build native dan aplikasi Android.
- **Lisensi:** mengikuti lisensi masing-masing komponen.

### Gradle & Android Gradle Plugin

- **Sumber:** Gradle, Google
- **Keterangan:** Build system dan plugin Android.
- **Lisensi:** Apache License 2.0.

## 2. Referensi Komunitas

Referensi berikut dipakai untuk membandingkan perilaku protokol, struktur data, dan API Lua komunitas. Bukan bagian dari source code Deepest dan tidak didistribusikan ulang di repo ini.

| Referensi | Kegunaan |
|---|---|
| **Growlauncher API Documentation** (IniEyyy / PowerKuy) | Pembanding nama fungsi, alias, dan struktur tabel Lua |
| **PowerKuy / Growpai `LuaDocs.md`** | Pembanding perilaku API Lua |
| **GENTA docs** | Pembanding API komunitas |
| **nxrth** | Referensi protokol dan ENet (sumber ENet yang di-vendor) |
| **DeepInternal** | Referensi kompatibilitas API dan nama-nama callback/registry |
| **osgt** dan dokumentasi komunitas lain | Referensi tambahan protokol/format data |

## 3. Aset Game

- **`app/src/main/assets/items.dat`** — database item game untuk `ItemDb`. Hak atas data dan aset game tetap milik pemiliknya masing-masing.

## 4. Kontribusi Project

- **UI, engine C++20, JNI bridge, automation, Lua executor, dokumentasi:** tim Deepest / kontributor project.
- **Deepest** tidak berafiliasi dengan Growtopia, Ubisoft, atau pemilik merek terkait.

## 5. Lisensi Project

Belum ada file `LICENSE` khusus di repo ini. Sebelum mendistribusikan ulang, pemilik project sebaiknya menambahkan lisensi yang diinginkan dan memastikan semua komponen pihak ketiga tetap mematuhi lisensinya masing-masing.

## 6. Checklist Atribusi

- [x] ENet disebut sebagai sumber dari `github.com/northXD` beserta lokasi vendornya.
- [x] Lua 5.4 disebut sebagai library embedded dari `lua.org`.
- [x] Toolchain Android SDK/NDK/CMake dan Gradle/AGP disebut.
- [x] Referensi komunitas disebut sebagai pembanding, bukan salinan kode.
- [x] Aset `items.dat` disebut.

Jika menambah library baru, tambahkan entri di tabel atas, sertakan lisensi asli di `third_party/`, dan perbarui dokumen ini serta bagian kredit di `README.md`.
