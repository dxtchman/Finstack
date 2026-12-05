# Finstack for Linux and macOS

A native Qt 6 app (C++, with Qt Quick for the window) over the same C++ core as the phone. Media's home page with
the spotlight and Quick movie, Music laid out like the Sonicwave desktop app (a sidebar, the page, a player bar),
sentence playlists, radio modes, the DJ, and songs from folders you pick.

Finstack never asks for access to all your files: it reads only the music folders you choose, during server setup
or later under Local.

```
cmake -S . -B build-desktop -G Ninja -DCMAKE_BUILD_TYPE=Release -DFINSTACK_WITH_MEDIA=ON -DFINSTACK_BUILD_DESKTOP=ON
cmake --build build-desktop --target finstack-desktop
```

Needs Qt 6.4 or newer (Base, Declarative, Quick Controls, Quick Dialogs), FFmpeg, libmpv and OpenSSL. CI builds it for
Linux (x64: `Finstack-x86_64.AppImage`, one file with its own Qt, FFmpeg and mpv that runs on any recent
distribution; make it executable and open it) and macOS (Apple Silicon, an app bundle made with macdeployqt).

Films and shows play in their own window, handed to libmpv. On Wayland the app runs through XWayland so the player
can draw into it; set `QT_QPA_PLATFORM` to choose otherwise.
