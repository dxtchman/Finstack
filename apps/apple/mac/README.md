# Firefin for the Mac

A native SwiftUI app (with AppKit for the video window) over the C++ core, through the core's C interface. SwiftUI
draws everything; the core does the work: servers, the library copy, mixes, the music and video players.

- **Window:** the phone's layout in its Glass theme (docs/desktop-look.md): Media, Music and Profile as tabs in a
  floating glass tab bar at the bottom, the tab's header (its title opens a menu of the tabs; Settings and Refresh as
  round glass buttons), the glass search field, the section chips, the section's page, and the mini player floating
  above the tab bar. Albums, artists, films and the queue open as pages over the tabs with a round glass back button.
  The system's Liquid Glass on macOS 26, frosted glass before, with the phone's rim and sheen either way. Escape goes
  back, Space plays and pauses, ⌘F searches, ⌘1–3 change tabs, ⌘, opens the tab's settings.
- **Media:** the spotlight, Quick movie and the home rows; films and shows play in their own window (libmpv draws
  into its view).
- **Music:** For You (playlists from a sentence, the ones the DJ made, the mixes), songs, albums, artists, playlists,
  genres, internet radio, search, Sonic radio, and Now Playing with the radios for when the queue runs out.
- **On this Mac:** songs from folders you pick in the system's folder picker. Firefin never asks for access to all
  your files.
- **Under the hood:** server requests through URLSession, sign-in tokens in the Keychain, the players' reads through
  the core.

```
cmake -S . -B build-mac -G Ninja -DCMAKE_BUILD_TYPE=Release -DFIREFIN_WITH_MEDIA=ON -DFIREFIN_BUILD_MAC_APP=ON \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0
cmake --build build-mac --target firefin-mac       # build-mac/apps/apple/mac/Firefin.app
```

Needs Xcode (Swift 5.9 or newer), and FFmpeg, mpv and OpenSSL from Homebrew. CI builds it on Apple Silicon, makes
the icon (`Firefin.icns` from `AppIcon.png`, with `sips` and `iconutil`), puts those libraries inside the app with
dylibbundler and signs it ad hoc; macOS 14 or newer.

**Installing and updates.** Unzip `Firefin-mac.zip` from [the latest release](https://github.com/dxtchman/Firefin/releases/latest)
and move Firefin to Applications; the app isn't notarised, so the first time right-click it and choose Open. From
then on it updates itself ([docs/updates.md](../../../docs/updates.md)): the core downloads the new zip and checks
it against the release's checksums, the app unpacks it with `ditto` and checks it's Firefin (the same bundle id,
the version it should be, `codesign --verify`), and **Restart to update** in Profile quits and lets
`update-helper.sh` (in the app's Resources) move the old bundle aside, move the new one in and open it. Where the
app's folder can't be written to (or the app was opened straight from the download), Profile's Updates card links
to the release instead. The version is the build's (`-DFIREFIN_VERSION=0.1.<number>` fills `CFBundleShortVersionString`);
without it the app is 0.1.0, a development build that never updates itself.

Firefin was called Finstack before. The first start moves `~/Library/Application Support/Finstack` to `Firefin`,
copies the old app's settings and its Keychain items (service "Finstack": the sign-in tokens) over, once; macOS
may ask whether Firefin may read the old items.
