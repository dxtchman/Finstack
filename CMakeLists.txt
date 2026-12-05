cmake_minimum_required(VERSION 3.21)

project(Finstack
    VERSION 0.1.0
    DESCRIPTION "Finstack: one client for Jellyfin, Plex, Emby, Navidrome, Audiobookshelf and more"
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
    set(_fs_desktop OFF)
else()
    set(_fs_desktop ON)
endif()
option(FINSTACK_WITH_HTTPLIB "Built-in HTTP(S) client (cpp-httplib + OpenSSL)" ${_fs_desktop})
option(FINSTACK_BUILD_TESTS "Build the tests" ${_fs_desktop})
option(FINSTACK_BUILD_TOOLS "Build finstack-cli" ${_fs_desktop})
option(FINSTACK_BUILD_AUDIO_TESTS "Also build Sonica's sound tests" ${_fs_desktop})
option(FINSTACK_BUILD_SIDECAR "Build finstack-sidecar, the PC companion (Linux)" OFF)
option(FINSTACK_BUILD_LINUX_APP "Build the Linux app (Qt 6, apps/linux)" OFF)
option(FINSTACK_BUILD_MAC_APP "Build the Mac app (SwiftUI, apps/apple/mac)" OFF)
option(FINSTACK_BUILD_JNI_HOSTTEST "Build the Android JNI layer for this computer's JVM (apps/android/hosttest)" OFF)
# The players: Sonica decodes and plays music (FFmpeg + miniaudio), libmpv plays video. Desktops find FFmpeg and
# libmpv with pkg-config; Android passes -DFINSTACK_MEDIA_ROOT=<core/video/cmake/build-libmpv.sh's install dir>,
# which holds the one FFmpeg both share.
option(FINSTACK_WITH_MEDIA "Music and video players (FFmpeg, miniaudio, libmpv)" OFF)
set(FINSTACK_MEDIA_ROOT "" CACHE PATH "FFmpeg and libmpv for this platform (include/ and lib/)")

if(FINSTACK_BUILD_TESTS OR FINSTACK_BUILD_AUDIO_TESTS)
    enable_testing()
endif()

# The Sonica engine (core/audio): Finstack's music engine. Without the players only its sound chain is linked.
set(SONICA_WITH_FFMPEG ${FINSTACK_WITH_MEDIA} CACHE BOOL "" FORCE)
set(SONICA_WITH_OUTPUT ${FINSTACK_WITH_MEDIA} CACHE BOOL "" FORCE)
if(FINSTACK_WITH_MEDIA AND FINSTACK_MEDIA_ROOT)
    set(FFMPEG_ROOT "${FINSTACK_MEDIA_ROOT}" CACHE PATH "" FORCE)
endif()
set(SONICA_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(SONICA_BUILD_TESTS ${FINSTACK_BUILD_AUDIO_TESTS} CACHE BOOL "" FORCE)
add_subdirectory(core/audio)

if(FINSTACK_WITH_HTTPLIB)
    find_package(OpenSSL 3 REQUIRED)
endif()
add_subdirectory(core)
if(FINSTACK_BUILD_SIDECAR AND NOT ANDROID)
    add_subdirectory(sidecar)
endif()

if(ANDROID)
    add_subdirectory(apps/android/native)
elseif(FINSTACK_BUILD_JNI_HOSTTEST)
    add_subdirectory(apps/android/hosttest)
endif()

if(FINSTACK_BUILD_LINUX_APP AND NOT ANDROID AND NOT APPLE)
    add_subdirectory(apps/linux)
endif()
if(FINSTACK_BUILD_MAC_APP AND APPLE AND NOT IOS)
    add_subdirectory(apps/apple/mac)
endif()

if(FINSTACK_BUILD_TOOLS)
    add_subdirectory(tools/finstack-cli)
endif()

if(FINSTACK_BUILD_TESTS)
    add_subdirectory(tests)
endif()
