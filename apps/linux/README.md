# Firefin for Linux

A native Qt 6 app (C++, with Qt Quick for the window) over the same C++ core as the phone. The Mac has its own
SwiftUI app in [apps/apple/mac](../apple/mac/README.md). It looks and works like the phone in its Glass theme
([docs/desktop-look.md](../../docs/desktop-look.md)): Media, Music and Profile in a floating glass tab bar, the
mini player above it, Media's spotlight and Quick movie, Music's For You, libraries with the letter scrubber, Now
playing with the record and lyrics, sentence playlists, radio modes, the DJ, and songs from folders you pick.

Firefin never asks for access to all your files: it reads only the music folders you choose, during server setup
or later under Local.

```
cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release -DFIREFIN_WITH_MEDIA=ON -DFIREFIN_BUILD_LINUX_APP=ON
cmake --build build-linux --target firefin-desktop
```

Needs Qt 6.4 or newer (Base, Declarative, Quick Controls, Quick Dialogs), FFmpeg, libmpv and OpenSSL. CI builds
`Firefin-x86_64.AppImage`: one file with its own Qt, FFmpeg and mpv that runs on any recent distribution (make it
executable and open it).

**Updates.** Run from the AppImage, Firefin updates itself ([docs/updates.md](../../docs/updates.md)): the core
downloads the new `Firefin-x86_64.AppImage` and checks it against the release's checksums, the app copies it
beside the one it runs from (`$APPIMAGE`), makes it executable and renames it over the old file in one step
(`src/appimage_update.hpp`), and **Restart to update** in Profile starts it. That needs the AppImage's folder to be
writable; otherwise, and for a build that isn't an AppImage, Profile's Updates card links to the release. A build
configured without `-DFIREFIN_VERSION=0.1.<number>` is version 0.1.0, a development build that never updates itself.

Firefin was called Finstack before. When Firefin has no data folder yet, its first start moves the old app's
(`~/.local/share/Finstack/Finstack`: the database with the sign-in, and the sound files) to
`~/.local/share/Firefin/Firefin`, and `~/.config/Finstack` to `~/.config/Firefin`. Quit the old app first.

Films and shows play in their own window, handed to libmpv. On Wayland the app runs through XWayland so the player
can draw into it; set `QT_QPA_PLATFORM` to choose otherwise.
