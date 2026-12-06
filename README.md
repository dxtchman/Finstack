# Firefin

**Your music, movies and shows in one beautiful app.**

Firefin connects to Jellyfin, Plex, Emby, Silo, Navidrome, Audiobookshelf and more, so your self-hosted media
stays yours while your library feels simple to use.

The bottom bar fills itself from what your servers have: **Movies/TV, Music, Books, Games, Photos, Drive**, and
**Profile** last. Music is Sonica. Every part has themes: Cinema, Glass and Wave to start.

Firefin is free and open source under the [Mozilla Public License 2.0](LICENSE).

## Download

| Platform | Download |
|---|---|
| Android | [Download the latest Android APK](https://github.com/dxtchman/Firefin/releases/latest) (`Firefin-0.1.N.apk`) |
| Linux | Download `Firefin-x86_64.AppImage` from the same [release page](https://github.com/dxtchman/Firefin/releases/latest) |
| macOS | Download `Firefin-mac.zip` from the same [release page](https://github.com/dxtchman/Firefin/releases/latest) |

You only do this once: **Firefin updates itself.** It looks for a new version every few hours, downloads it in the
background and offers it when it's ready; **Profile → Updates** has **Check for updates**, what's new, and a switch
to turn the automatic part off.

- **Android:** open the release page on the phone, expand **Assets**, and tap the APK. Android may ask you to allow
  the install. The first Firefin install is separate from the older Finstack app. The first update from inside the
  app asks once more (allow installs from Firefin, and confirm); after that, updates install with one tap.
- **Linux:** make the AppImage executable and open it. Keep it in a folder you can write to (`~/Applications`,
  say): it replaces itself, and **Restart to update** starts the new one.
- **macOS:** unzip, move Firefin to Applications, and the first time right-click it and choose **Open**.
  **Restart to update** swaps the new version in.

[More about updates](docs/updates.md): how they're checked, and what to do when Firefin can't update itself.

## What you can do today

- Sign in to your self-hosted server and let Firefin build the bottom bar from your libraries.
- Browse and play movies, shows and music, with resume, subtitles, background playback and media controls.
- Use Cinema, Glass or Wave themes, plus music controls such as crossfade, leveling, EQ and Automix.
- Explore Now Playing, DJ playlists, Connect, Stats and your personal taste profile.

## Where it stands

Firefin is in an active **Android preview**. See [the roadmap](docs/roadmap.md) for the larger platform plan.

| Part | Status |
|---|---|
| C++ core: command bus, Jellyfin connector, database, settings, themes | Working, tested on Linux |
| Sonica engine (`core/audio`) | Sound chain linked; decoding and playback come in Phase 1 |
| `firefin-cli` (Linux, Windows, Mac) | Finds servers, signs in, lists tabs and libraries |
| Android app | Preview available: media, music, themes, profile and in-app updates |
| Linux and Mac apps | Preview builds available from the release page |
| iPhone, Windows apps; TVs; Sidecar; Jellyfin plugin | In progress |

## How it fits together

One engine, written once in C++20, does the work on every device. Each platform adds only its screens and the
system features only it has.

```
  Android            iPhone, Apple TV,   Windows     Linux       Samsung, LG TVs
  Kotlin + Compose   Mac: SwiftUI        WinUI 3     Qt 6        web + WebAssembly
        |                  |                |           |              |
        +------------- firefin.h: one C interface ----------------------+
                                  |
        +-----------------------------------------------------+
        |             the Firefin core (C++20)                |
        |  server connectors  Jellyfin, then Emby, Plex, ...  |
        |  music              the Sonica engine (core/audio)  |
        |  library + sync     SQLite                          |
        |  themes, settings                                   |
        +-----------------------------------------------------+
```

The core is driven through one function, `ff_core_call(core, "command", "{json}")`, so each platform's glue
stays small. The commands are listed in [docs/core-commands.md](docs/core-commands.md).

## Repository layout

| Folder | What it is |
|---|---|
| `core/` | The C++20 core and its C interface (`core/include/firefin/firefin.h`) |
| `core/audio/` | The Sonica engine: decoding, the sound chain, Automix, DJ Deck |
| `apps/android/` | The Android app (Kotlin + Compose) |
| `apps/apple/`, `apps/windows/`, `apps/linux/`, `apps/web/`, `apps/roku/` | The other platforms (later phases) |
| `sidecar/` | Firefin Sidecar, the desktop companion (Phase 3) |
| `plugin-jellyfin/` | The Firefin Sidecar plugin for Jellyfin (Phase 3) |
| `themes/` | Cinema, Glass and Wave, and the theme format |
| `tools/firefin-cli/` | The core from a terminal |
| `tests/` | The core's tests |

## Building

### The core, tests and `firefin-cli`

Needs CMake 3.21+, a C++20 compiler and OpenSSL 3.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure

./build/tools/firefin-cli/firefin-cli find 192.168.1.20
./build/tools/firefin-cli/firefin-cli signin 192.168.1.20 andy
./build/tools/firefin-cli/firefin-cli libraries
```

On Fedora: `sudo dnf install cmake ninja-build gcc-c++ openssl-devel`.

### The Android app

See [apps/android/README.md](apps/android/README.md) for Android details. To install on a phone, open
[the latest release](https://github.com/dxtchman/Firefin/releases/latest), open **Assets**, and tap the APK; the
app updates itself from then on.
