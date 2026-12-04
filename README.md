# Finstack

One app for all your self-hosted media servers: Jellyfin, Plex, Emby, Silo, Navidrome, Audiobookshelf and more.

The bottom bar fills itself from what your servers have: **Movies/TV, Music, Books, Games, Photos, Drive**, and
**Profile** last. Music is Sonica. Every part has themes: Cinema, Glass and Wave to start.

Finstack is free and open source under the [Mozilla Public License 2.0](LICENSE).

## Where it stands

Finstack is in **Phase 1: Android, Movies/TV, Music and Profile**. See [the roadmap](docs/roadmap.md) for all eight phases.

| Part | Status |
|---|---|
| C++ core: command bus, Jellyfin connector, database, settings, themes | Working, tested on Linux |
| Sonica engine (`core/audio`) | Sound chain linked; decoding and playback come in Phase 1 |
| `finstack-cli` (Linux, Windows, Mac) | Finds servers, signs in, lists tabs and libraries |
| Android app | Sign in to Jellyfin, bottom bar from your libraries, themes |
| iPhone, Mac, Windows, Linux apps; TVs; Sidecar; Jellyfin plugin | Later phases |

## How it fits together

One engine, written once in C++20, does the work on every device. Each platform adds only its screens and the
system features only it has.

```
  Android            iPhone, Apple TV,   Windows     Linux       Samsung, LG TVs
  Kotlin + Compose   Mac: SwiftUI        WinUI 3     Qt 6        web + WebAssembly
        |                  |                |           |              |
        +------------- finstack.h: one C interface ---------------------+
                                  |
        +-----------------------------------------------------+
        |             the Finstack core (C++20)               |
        |  server connectors  Jellyfin, then Emby, Plex, ...  |
        |  music              the Sonica engine (core/audio)  |
        |  library + sync     SQLite                          |
        |  themes, settings                                   |
        +-----------------------------------------------------+
```

The core is driven through one function, `fs_core_call(core, "command", "{json}")`, so each platform's glue
stays small. The commands are listed in [docs/core-commands.md](docs/core-commands.md).

## Repository layout

| Folder | What it is |
|---|---|
| `core/` | The C++20 core and its C interface (`core/include/finstack/finstack.h`) |
| `core/audio/` | The Sonica engine: decoding, the sound chain, Automix, DJ Deck |
| `apps/android/` | The Android app (Kotlin + Compose) |
| `apps/apple/`, `apps/windows/`, `apps/linux/`, `apps/web/`, `apps/roku/` | The other platforms (later phases) |
| `sidecar/` | Finstack Sidecar, the desktop companion (Phase 3) |
| `plugin-jellyfin/` | The Finstack Sidecar plugin for Jellyfin (Phase 3) |
| `themes/` | Cinema, Glass and Wave, and the theme format |
| `tools/finstack-cli/` | The core from a terminal |
| `tests/` | The core's tests |

## Building

### The core, tests and `finstack-cli`

Needs CMake 3.21+, a C++20 compiler and OpenSSL 3.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure

./build/tools/finstack-cli/finstack-cli find 192.168.1.20
./build/tools/finstack-cli/finstack-cli signin 192.168.1.20 andy
./build/tools/finstack-cli/finstack-cli libraries
```

On Fedora: `sudo dnf install cmake ninja-build gcc-c++ openssl-devel`.

### The Android app

See [apps/android/README.md](apps/android/README.md). To install on a phone, open
[the android-preview release](https://github.com/dxtchman/finstack/releases/tag/android-preview) there and tap
the APK.
