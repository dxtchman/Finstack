cmake_minimum_required(VERSION 3.21)

# What this build calls itself. CI passes -DFIREFIN_VERSION=0.1.<its run number>, the same on every platform (the
# Android app's versionName is that too), so the apps can tell whether a release on GitHub is newer than they are.
# A build made by hand stays 0.1.0: a development build, which never updates itself.
set(FIREFIN_VERSION "0.1.0" CACHE STRING "This build's version: 0.1.<CI run number>, or 0.1.0 for one made by hand")
if(NOT FIREFIN_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "FIREFIN_VERSION must be three numbers like 0.1.123, not \"${FIREFIN_VERSION}\"")
endif()

project(Firefin
    VERSION ${FIREFIN_VERSION}
    DESCRIPTION "Firefin: one client for Jellyfin, Plex, Emby, Navidrome, Audiobookshelf and more"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Desktop builds talk HTTP(S) through cpp-httplib + OpenSSL. Phones and the web hand the core their own HTTP
# (HttpURLConnection on Android, URLSession on Apple), so they follow the system's certificates,
# proxies and network rules.
if(ANDROID OR IOS OR EMSCRIPTEN)
    set(_ff_desktop OFF)
else()
    set(_ff_desktop ON)
endif()
option(FIREFIN_WITH_HTTPLIB "Built-in HTTP(S) client (cpp-httplib + OpenSSL)" ${_ff_desktop})
option(FIREFIN_BUILD_TESTS "Build the tests" ${_ff_desktop})
option(FIREFIN_BUILD_TOOLS "Build firefin-cli" ${_ff_desktop})
option(FIREFIN_BUILD_AUDIO_TESTS "Also build Sonica's sound tests" ${_ff_desktop})
option(FIREFIN_BUILD_SIDECAR "Build firefin-sidecar, the PC companion (Linux)" OFF)
option(FIREFIN_BUILD_LINUX_APP "Build the Linux app (Qt 6, apps/linux)" OFF)
option(FIREFIN_BUILD_MAC_APP "Build the Mac app (SwiftUI, apps/apple/mac)" OFF)
option(FIREFIN_BUILD_JNI_HOSTTEST "Build the Android JNI layer for this computer's JVM (apps/android/hosttest)" OFF)
# The players: Sonica decodes and plays music (FFmpeg + miniaudio), libmpv plays video. Desktops find FFmpeg and
# libmpv with pkg-config; Android passes -DFIREFIN_MEDIA_ROOT=<core/video/cmake/build-libmpv.sh's install dir>,
# which holds the one FFmpeg both share.
option(FIREFIN_WITH_MEDIA "Music and video players (FFmpeg, miniaudio, libmpv)" OFF)
set(FIREFIN_MEDIA_ROOT "" CACHE PATH "FFmpeg and libmpv for this platform (include/ and lib/)")

if(FIREFIN_BUILD_TESTS OR FIREFIN_BUILD_AUDIO_TESTS)
    enable_testing()
endif()

# The Sonica engine (core/audio): Firefin's music engine. Without the players only its sound chain is linked.
set(SONICA_WITH_FFMPEG ${FIREFIN_WITH_MEDIA} CACHE BOOL "" FORCE)
set(SONICA_WITH_OUTPUT ${FIREFIN_WITH_MEDIA} CACHE BOOL "" FORCE)
if(FIREFIN_WITH_MEDIA AND FIREFIN_MEDIA_ROOT)
    set(FFMPEG_ROOT "${FIREFIN_MEDIA_ROOT}" CACHE PATH "" FORCE)
endif()
set(SONICA_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(SONICA_BUILD_TESTS ${FIREFIN_BUILD_AUDIO_TESTS} CACHE BOOL "" FORCE)
add_subdirectory(core/audio)

if(FIREFIN_WITH_HTTPLIB)
    find_package(OpenSSL 3 REQUIRED)
endif()
add_subdirectory(core)
if(FIREFIN_BUILD_SIDECAR AND NOT ANDROID)
    add_subdirectory(sidecar)
endif()

if(ANDROID)
    add_subdirectory(apps/android/native)
elseif(FIREFIN_BUILD_JNI_HOSTTEST)
    add_subdirectory(apps/android/hosttest)
endif()

if(FIREFIN_BUILD_LINUX_APP AND NOT ANDROID AND NOT APPLE)
    add_subdirectory(apps/linux)
endif()
if(FIREFIN_BUILD_MAC_APP AND APPLE AND NOT IOS)
    add_subdirectory(apps/apple/mac)
endif()

if(FIREFIN_BUILD_TOOLS)
    add_subdirectory(tools/firefin-cli)
endif()

if(FIREFIN_BUILD_TESTS)
    add_subdirectory(tests)
endif()
