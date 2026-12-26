# Build & Instalasi

## 1. Persyaratan

| Komponen | Versi / Lokasi |
|---|---|
| Android SDK Platform | **36** |
| Android Build Tools | **36.1.0** |
| Android NDK | **27.0.12077973** |
| CMake | **3.22.1** |
| Gradle | **8.13** |
| Android Gradle Plugin | **8.13.2** |
| JDK untuk Gradle | JDK 21 (Android Studio JBR) |
| Target compile Java | 17 |
| Min SDK | 26 (Android 8.0) |
| Target SDK | 35 |
| ABI | `arm64-v8a`, `x86_64` |
| Compiler C++ | C++20, flag `-O2 -fexceptions -frtti` |

> **Penting:** gunakan Gradle 8.13. Gradle 9.x tidak kompatibel dengan AGP 8.13.2 dan akan gagal dengan error `InternalProblems ... removed in Gradle 9.6.0`.

Repo ini tidak menyertakan Gradle Wrapper (`gradlew`). Gunakan Gradle 8.13 yang terpasang di mesin atau CI.

## 2. Konfigurasi Project

- `applicationId` / namespace: `com.deepest.app`
- `versionCode`: 1
- `versionName`: `1.0`
- `compileSdk`: 36
- `buildToolsVersion`: `36.1.0`
- `minSdk`: 26
- `targetSdk`: 35
- `ndkVersion`: `27.0.12077973`
- Tidak ada dependency Gradle eksternal; UI memakai `android.*`.
- Native library: `libdeepest.so` dari `app/src/main/cpp/CMakeLists.txt`.
- Library yang di-vendor:
  - `third_party/enet` — ENet dari `https://github.com/northXD`
  - `third_party/lua54` — Lua 5.4 dari `lua.org`

`gradle.properties` mengunci `org.gradle.java.home` ke Android Studio JBR (JDK 21).

## 3. Build Debug

### Windows PowerShell

Jalankan dari root project `D:\Deepest`:

```powershell
& 'C:\Users\HYPE AMD\.gradle\wrapper\dists\gradle-8.13-bin\5xuhj0ry160q40clulazy9h7d\gradle-8.13\bin\gradle.bat' :app:assembleDebug --console=plain
```

Jika `gradle` 8.13 ada di `PATH`:

```powershell
gradle :app:assembleDebug --console=plain
```

### Output

```text
app/build/outputs/apk/debug/app-debug.apk
```

Build pertama akan mengompilasi native C++ untuk `arm64-v8a` dan `x86_64`; build berikutnya memakai cache di `app/.cxx`.

## 4. Build Bersih

Jika ada error aneh setelah mengubah CMake atau source native:

```powershell
& 'C:\Users\HYPE AMD\.gradle\wrapper\dists\gradle-8.13-bin\5xuhj0ry160q40clulazy9h7d\gradle-8.13\bin\gradle.bat' clean :app:assembleDebug --console=plain
```

Atau hapus cache native:

```powershell
Remove-Item -Recurse -Force app\.cxx, app\build\intermediates\cxx -ErrorAction SilentlyContinue
```

## 5. Install ke Perangkat

Aktifkan USB debugging, sambungkan perangkat/emulator, lalu:

```powershell
& 'C:\Users\HYPE AMD\AppData\Local\Android\Sdk\platform-tools\adb.exe' install -r 'app\build\outputs\apk\debug\app-debug.apk'
```

Cek perangkat:

```powershell
adb devices
```

APK debug berisi ABI `arm64-v8a` (mayoritas HP modern) dan `x86_64` (emulator). Jika perangkat memakai ABI lain, APK tidak bisa dipasang; tambahkan ABI di `app/build.gradle` lalu rebuild.

## 6. Logging dan Debug

Log native memakai tag `Deepest`:

```powershell
adb logcat -s Deepest
```

Log bot per akun tersedia di aplikasi:

- Tab **Bots → Logs** — log aktivitas bot.
- Tab **Bots → Debug** — debug log verbose (tergantung `debugMask`).
- File mirror snapshot: `<filesDir>/live_snapshot.json` (biasanya `/data/data/com.deepest.app/files/live_snapshot.json`).

Untuk mengambil file dari perangkat debug:

```powershell
adb shell run-as com.deepest.app cat files/bot.json
adb shell run-as com.deepest.app cat files/live_snapshot.json
```

## 7. Verifikasi

Project ini belum memiliki unit test. Verifikasi perubahan dilakukan dengan:

1. `:app:assembleDebug` sukses (Java + native terkompilasi).
2. Install APK ke perangkat/emulator.
3. Jalankan aplikasi, cek tidak ada crash saat start.
4. Uji alur yang berubah (login, packet, automation, Lua, UI).

## 8. Menambah File Native

Setiap file `.cpp`/`.c` baru di `app/src/main/cpp` harus ditambahkan ke daftar source `add_library(deepest SHARED ...)` di `CMakeLists.txt`, atau linker akan gagal menemukan simbol.

Setelah mengubah `CMakeLists.txt`, lakukan clean build agar konfigurasi CMake di-regenerate.

## 9. Build Release (Catatan)

Project saat ini dikonfigurasi untuk debug. Untuk distribusi release, tambahkan `signingConfigs` dan `buildTypes.release` di `app/build.gradle`; tanpa itu APK release tidak ditandatangani dan tidak bisa dipasang langsung.

## 10. Troubleshooting Build

| Gejala | Penyebab umum | Solusi |
|---|---|---|
| `InternalProblems ... Gradle 9.6.0` | Gradle terlalu baru | Pakai Gradle 8.13 |
| `NDK not found` / `CMake not found` | SDK komponen belum terpasang | Install NDK `27.0.12077973` dan CMake `3.22.1` via SDK Manager |
| Error `undefined reference` saat link | File `.cpp` baru belum masuk `CMakeLists.txt` | Tambahkan ke `add_library` lalu clean build |
| `Execution failed for task ':app:compileDebugJavaWithJavac'` | JDK salah | Pastikan `org.gradle.java.home` menunjuk JBR JDK 21 |
| APK tidak bisa diinstall (`INSTALL_FAILED_NO_MATCHING_ABIS`) | ABI perangkat tidak didukung | Gunakan perangkat `arm64-v8a`/emulator `x86_64`, atau tambah ABI |
| Native error saat runtime | Protokol game berubah / token tidak valid | Cek `adb logcat -s Deepest`, lalu sesuaikan konstanta di `gt_protocol.hpp` / `gt_login.cpp` |

Masalah runtime (login, koneksi, Lua): [TROUBLESHOOTING.md](TROUBLESHOOTING.md)
