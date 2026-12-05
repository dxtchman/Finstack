# Finstack for Linux

A native Qt 6 app (C++, with Qt Quick for the window) over the same C++ core as the phone. The Mac has its own
SwiftUI app in [apps/apple/mac](../apple/mac/README.md). Media's home page with
the spotlight and Quick movie, Music laid out like the Sonicwave desktop app (a sidebar, the page, a player bar),
sentence playlists, radio modes, the DJ, and songs from folders you pick.

Finstack never asks for access to all your files: it reads only the music folders you choose, during server setup
or later under Local.

```
cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release -DFINSTACK_WITH_MEDIA=ON -DFINSTACK_BUILD_LINUX_APP=ON
cmake --build build-linux --target finstack-desktop
```

Needs Qt 6.4 or newer (Base, Declarative, Quick Controls, Quick Dialogs), FFmpeg, libmpv and OpenSSL. CI builds
`Finstack-x86_64.AppImage`: one file with its own Qt, FFmpeg and mpv that runs on any recent distribution (make it
executable and open it).

Films and shows play in their own window, handed to libmpv. On Wayland the app runs through XWayland so the player
can draw into it; set `QT_QPA_PLATFORM` to choose otherwise.
