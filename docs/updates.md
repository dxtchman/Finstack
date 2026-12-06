# Updates

Firefin updates itself on the phone, on Linux and on the Mac. It looks at Firefin's releases on GitHub, downloads
the new version in the background, and asks once before putting it in place.

## What you see

**Profile → Updates** (at the foot of Profile) shows the version you have, how things stand, and:

- **Check for updates**: looks now.
- **Update automatically** (on to start with): Firefin looks every six hours while it runs (and when it opens, if
  the last look is older than that), downloads a new version in the background, and tells you when it's ready. On
  the phone it downloads by itself only on Wi-Fi; **Download** fetches it on mobile data when you ask.
- The download's progress, and what's new in the version that's out.
- **Install** (phone) or **Restart to update** (Linux, Mac) once it's ready.

When a version becomes ready in the background, a small glass banner offers it once. **Later** closes it; the
Updates card keeps it until you take it. After the update, Firefin opens with "Updated to Firefin 0.1.N".

Turning **Update automatically** off stops the looking and the downloading; Check for updates still works.

## Installing the first time

Every release is at **<https://github.com/dxtchman/Firefin/releases/latest>**.

| | First install | Updates after that |
|---|---|---|
| **Android** | Open the release page on the phone, tap `Firefin-0.1.N.apk` under Assets, and allow your browser to install it when Android asks. | In the app. The first time, Android asks you to allow **installs from Firefin** (a switch in Settings; switch it on, go back, tap Install again) and to confirm the update. From then on, on Android 12 or newer, updates install without another question. |
| **Linux** | Download `Firefin-x86_64.AppImage`, keep it somewhere you can write to (`~/Applications`, say), make it executable (`chmod +x`) and open it. | In the app: the AppImage replaces itself and **Restart to update** starts the new one. |
| **Mac** (Apple Silicon, macOS 14+) | Download `Firefin-mac.zip`, unzip it and move **Firefin** to Applications. The app isn't notarised: the first time, right-click it and choose **Open** (or allow it under System Settings → Privacy & Security). | In the app: **Restart to update** quits, swaps the new app in and opens it. |

Where Firefin can't put an update in place itself, the Updates card says why and gives a **Download** link to the
release instead:

- **Linux**: Firefin isn't running from its AppImage (it was built from source or installed another way), or the
  folder the AppImage is in can't be written to.
- **Mac**: the app's folder can't be written to, or the app was opened straight from the download without being
  moved (macOS then runs a hidden read-only copy): move it to Applications.
- **Android**: the build isn't signed with Firefin's release key (one made on your own computer, or from a fork). It
  says "This build can't update itself"; install a release once and it updates from then on.

A build made by hand (version `0.1.0`) is a **development build**: it says what the newest release is, but never
downloads or installs one.

## How it works

The same code does the looking and the downloading on every platform (the core, `core/src/updates.cpp`; commands in
[core-commands.md](core-commands.md#updates)):

1. **Check.** `https://api.github.com/repos/dxtchman/Firefin/releases/latest` is asked without signing in, with
   nothing but `Firefin/<version>` as the client name. GitHub allows such questions 60 times an hour per network;
   Firefin asks four times a day. The release's version (its tag, `v0.1.N`) is compared with the app's as numbers:
   only a newer one counts, and never a draft or a pre-release.
2. **Download.** This platform's file (`Firefin-<version>.apk`, `Firefin-x86_64.AppImage` or `Firefin-mac.zip`) is
   fetched over https from GitHub's own hosts only, into `updates/<version>/` in the app's data folder. A download
   that was cut off carries on from where it stopped, also after the app was closed.
3. **Verify.** The file's SHA-256 must be the one the release's `checksums.txt` lists for it. A file that doesn't
   match is thrown away; a release without checksums isn't installed at all. Only then is the update "ready".
4. **Install.** That part is each app's own:
   - **Android** compares the APK's signing certificate with the installed app's, then hands it to Android's
     package installer (`PackageInstaller`, with "no user action needed" on Android 12+). Android itself refuses
     anything not signed with the same key.
   - **Linux** copies the new AppImage beside the old one, makes it runnable, and renames it over the old one in a
     single step (the name always holds a whole AppImage). The running app keeps the old file until it quits.
   - **Mac** unpacks the zip with `ditto`, checks it's Firefin (the same bundle id, the version it should be, and
     `codesign --verify`), and on Restart a small helper waits for the app to quit, moves the old bundle aside,
     moves the new one in, removes the old one and opens the new one.
5. **Clean up.** Once the app runs the new version, the download is removed. Older downloads go as soon as a newer
   release is found.

## Releases

Every push to `main` that passes all of CI's checks is released (`.github/workflows/ci.yml`, job `release`, which
runs `tools/release.sh`):

- **`v0.1.<run number>`**, titled "Firefin 0.1.N" and marked latest, with `Firefin-0.1.N.apk` (signed with the
  release key; the job stops if it isn't), `Firefin-x86_64.AppImage`, `Firefin-mac.zip` and `checksums.txt`. Its
  notes are the subjects of the commits since the release before. Older releases stay.
- **`android-preview`**, a pre-release: the first Firefin builds (up to 0.1.112) look there for their updates, so
  it's replaced with the same three files each time. A phone on one of those builds updates once from there and
  from the releases after that.

Every build of one CI run carries the same version (`-DFIREFIN_VERSION=0.1.<run number>` for the core and the
desktop apps, the Android app's `versionName`), which is what makes the comparison work.

On every other branch, and on pull requests, the job `release-check` runs the same script as a dry run: it puts the
three files together under their release names, writes and checks `checksums.txt`, checks the APK's signature and
prints the notes, and publishes nothing.
