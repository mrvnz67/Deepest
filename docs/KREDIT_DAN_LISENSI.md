# Credits, Attribution & Licenses

Deepest builds on community libraries and references. This document records sources and attribution transparently.

## 1. Third-Party Libraries

### ENet

- **Source:** [github.com/northXD](https://github.com/northXD)
- **Project location:** `app/src/main/cpp/third_party/enet`
- **Notes:** UDP networking library for game connections. This copy is vendored and includes related SOCKS5 files (`nxrth_socks5.h`, `nxrth_socks5_stub.c`).
- **License:** ENet is released under the MIT License. Keep the original headers/licenses in the source files.

### Lua 5.4

- **Source:** [lua.org](https://www.lua.org/)
- **Project location:** `app/src/main/cpp/third_party/lua54`
- **Notes:** Embedded scripting engine for the Lua executor.
- **License:** MIT (see `third_party/lua54/README`).

### Android SDK, NDK, CMake

- **Source:** Google (Android SDK/NDK), Kitware (CMake)
- **Notes:** Native and Android application build toolchain.
- **License:** follows each component's own license.

### Gradle & Android Gradle Plugin

- **Source:** Gradle, Google
- **Notes:** Build system and Android plugin.
- **License:** Apache License 2.0.

## 2. Community References

The following references were used to compare community protocol behavior, data structures, and Lua APIs. They are not part of Deepest's source code and are not redistributed in this repository.

| Reference | Purpose |
|---|---|
| **Growlauncher API Documentation** (IniEyyy / PowerKuy) | Comparison for Lua function names, aliases, and table structures |
| **PowerKuy / Growpai `LuaDocs.md`** | Comparison for Lua API behavior |
| **GENTA docs** | Comparison for community APIs |
| **nxrth** | Protocol and ENet reference (source of the vendored ENet) |
| **DeepInternal** | Compatibility reference for API names and callback/registry names |
| **osgt** and other community documentation | Additional protocol/data format references |

## 3. Game Assets

- **`app/src/main/assets/items.dat`** — in-game item database for `ItemDb`. Rights to game data and assets remain with their respective owners.

## 4. Project Contributions

- **UI, C++20 engine, JNI bridge, automation, Lua executor, documentation:** Deepest team / project contributors.
- **Deepest** is not affiliated with Growtopia, Ubisoft, or the owners of any related trademarks.

## 5. Project License

Deepest is released under the **MIT License**. See the root [`LICENSE`](../LICENSE) file for the full text.

Vendored third-party components keep their own licenses:

- ENet — MIT
- Lua 5.4 — MIT

## 6. Attribution Checklist

- [x] ENet is credited to `github.com/northXD` with its vendored location.
- [x] Lua 5.4 is credited as an embedded library from `lua.org`.
- [x] Android SDK/NDK/CMake and Gradle/AGP are credited.
- [x] Community references are credited as comparisons, not copied code.
- [x] The `items.dat` asset is credited.
- [x] The project license (`LICENSE`) is included.

If you add a new library, add an entry to the table above, include the original license under `third_party/`, and update this document and the credits section in `README.md`.
