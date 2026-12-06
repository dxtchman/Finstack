# Firefin for Android

Kotlin + Jetpack Compose screens on top of the C++ core (`libfirefin.so`).

## Install

On the phone, open **[the android-preview release](https://github.com/dxtchman/Firefin/releases/tag/android-preview)**,
tap the APK and allow the install when Android asks. CI replaces it with every push to `main` that passes all
checks. Each build is signed with the same key, so new builds install over old ones and keep your sign-in.

That key is Firefin's release key, kept in the repository's secrets (`FIREFIN_KEYSTORE_B64`, the PKCS12 key store;
`FIREFIN_KEYSTORE_PASSWORD`, `FIREFIN_KEY_PASSWORD`; the alias, `firefin`, is set in the workflow itself, since as a
secret GitHub would hide that word all through the log). CI decodes it to a file outside the
checkout for the build and prints the APK's certificate SHA-256 in the "Signing certificate" step. Builds without
the secrets (forks' pull requests, your own computer) are signed with the debug key in `keystore/`, and don't
install over the release builds.

Firefin is a separate app from the old Finstack (`com.andy.firefin`): install it fresh and sign in again.

Every CI run (branches too) also keeps the APK as its **firefin-android** artifact on the Actions tab.

## What it does

- **Sign in to Jellyfin** (or Silo): type the address the way you would anywhere (`192.168.1.20`,
  `nas.local`, `media.example.com` or a full URL), then a password or a Quick Connect code approved from
  another device. Firefin tries the likely addresses and names what it finds.
- **The bottom bar fills itself** from your libraries: Movies/TV, Music, Books, Games, Photos, then Profile.
- **Movies/TV**: Continue watching, Next up and Latest; libraries with sort, filters and the letter bar; details
  for films, shows, seasons, episodes, collections and people; search; played and favourite marks.
- **The video player**: direct play whenever the file allows (the server converts it otherwise), resume,
  audio and subtitle tracks, speed, fit, skip intro and recap, the next episode with a countdown. The server is
  kept up to date, so other apps resume where you stopped.
- **Music**: the library copied to the phone for instant browsing (albums, artists, songs, search), album and
  artist pages, gapless playback or crossfade, a mini player, the full player and a queue you can reorder even
  while shuffled. Plays in the background, with controls in the notification, on the lock screen and on
  headphones. Pauses for calls and when headphones are unplugged.
- **Profile**: your servers, the theme (Cinema, Glass, Wave), playback settings (quality, audio and subtitle
  languages, subtitle size, intros, next episode, hardware decoding), sound settings (crossfade, leveling, EQ,
  balance, stereo width, mono, crossfeed) and the music library copy.

## How it fits together

| Piece | Where | What it does |
|---|---|---|
| `FirefinCore` | `app/src/main/java/com/andy/firefin/core/FirefinCore.kt` | Starts the core once per process; `call("command", params)` off the main thread |
| `FirefinNative` | `.../core/FirefinNative.kt` | The JNI functions; strings cross as UTF-8 byte arrays |
| `HttpBridge` | `.../core/HttpBridge.kt` | The core's HTTP, through HttpURLConnection, so the phone's certificates (including ones you installed for your server), proxies and network rules apply |
| `SecretBridge` | `.../core/SecretBridge.kt` | Sign-in tokens, encrypted with a key in the Android Keystore |
| `StreamBridge` | `.../core/StreamBridge.kt` | The players read films and songs through it, a range at a time, over the phone's HTTP |
| `EventBridge` | `.../core/EventBridge.kt` | What the core reports by itself (players' progress, sync progress) as a Flow |
| `Playback` | `.../ui/Playback.kt` | What's playing, music and video, for the screens and the media session |
| Screens | `.../ui/` | `SignInScreen`, `HomeScreen`, `MoviesTv`, `DetailsScreen`, `Player` (video), `Music`, `Settings`, themes from the core's theme files |
| Media session | `.../playback/` | `PlaybackService` (notification, lock screen, background), `CorePlayer` (the core's player as a Media3 player), `AudioGuard` (audio focus, headphones unplugged) |
| JNI | `native/jni/firefin_jni.cpp` | `libfirefin.so`: only the JNI functions are exported |
| Host test | `hosttest/run.sh` | Builds the JNI layer for a desktop JVM and drives it from Java stand-ins for the Kotlin classes |

Gradle builds the C++ through the repository's top-level `CMakeLists.txt` (NDK r28, arm64-v8a, 16 KB pages).

## Building it yourself

Needs JDK 17, Gradle 8.10, the Android SDK and NDK `28.2.13676358`.

```sh
cd apps/android
gradle :app:assembleRelease          # app/build/outputs/apk/release/
gradle :app:testReleaseUnitTest      # theme parsing, core replies, header handling
hosttest/run.sh                      # the JNI layer on this computer's JVM
```

Plain HTTP is allowed for servers on your home network; the app trusts certificates you installed on the
phone as well as the system's.
