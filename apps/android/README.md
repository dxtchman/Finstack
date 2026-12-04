# Finstack for Android

Kotlin + Jetpack Compose screens on top of the C++ core (`libfinstack.so`).

## Install

On the phone, open **[the android-preview release](https://github.com/dxtchman/finstack/releases/tag/android-preview)**,
tap the APK and allow the install when Android asks. CI replaces it with every push to `main` that passes all
checks. Each build is signed with the same key, so new builds install over old ones and keep your sign-in.

Every CI run (branches too) also keeps the APK as its **finstack-android** artifact on the Actions tab.

## What it does (Phase 0)

- **Sign in to Jellyfin** (or Silo): type the address the way you would anywhere (`192.168.1.20`,
  `nas.local`, `media.example.com` or a full URL). Finstack tries the likely addresses and names what it finds.
  It recognises Emby, Plex, Navidrome and Audiobookshelf too, and says which phase brings them.
- **The bottom bar fills itself** from your libraries: Movies/TV, Music, Books, Games, Photos, then Profile.
  It scrolls sideways when there are more tabs than fit.
- **Libraries** on each tab, with their artwork; refresh from the top bar. When the server can't be reached the
  saved list still shows.
- **Profile**: your servers (add another, sign out), the theme (Cinema, Glass, Wave), and version details.

## How it fits together

| Piece | Where | What it does |
|---|---|---|
| `FinstackCore` | `app/src/main/java/com/andy/finstack/core/FinstackCore.kt` | Starts the core once per process; `call("command", params)` off the main thread |
| `FinstackNative` | `.../core/FinstackNative.kt` | The JNI functions; strings cross as UTF-8 byte arrays |
| `HttpBridge` | `.../core/HttpBridge.kt` | The core's HTTP, through HttpURLConnection, so the phone's certificates (including ones you installed for your server), proxies and network rules apply |
| `SecretBridge` | `.../core/SecretBridge.kt` | Sign-in tokens, encrypted with a key in the Android Keystore |
| Screens | `.../ui/` | `SignInScreen`, `HomeScreen` (bottom bar, library grids, Profile), themes from the core's theme files |
| JNI | `native/jni/finstack_jni.cpp` | `libfinstack.so`: only the JNI functions are exported |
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
