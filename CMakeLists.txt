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
option(FINSTACK_BUILD_JNI_HOSTTEST "Build the Android JNI layer for this computer's JVM (apps/android/hosttest)" OFF)

if(FINSTACK_BUILD_TESTS OR FINSTACK_BUILD_AUDIO_TESTS)
    enable_testing()
endif()

# The Sonica engine (core/audio): Finstack's music engine. Phase 0 links the sound chain only; decoding (FFmpeg)
# and sound output join in Phase 1.
set(SONICA_WITH_FFMPEG OFF CACHE BOOL "" FORCE)
set(SONICA_WITH_OUTPUT OFF CACHE BOOL "" FORCE)
set(SONICA_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(SONICA_BUILD_TESTS ${FINSTACK_BUILD_AUDIO_TESTS} CACHE BOOL "" FORCE)
add_subdirectory(core/audio)

if(FINSTACK_WITH_HTTPLIB)
    find_package(OpenSSL 3 REQUIRED)
endif()
add_subdirectory(core)

if(ANDROID)
    add_subdirectory(apps/android/native)
elseif(FINSTACK_BUILD_JNI_HOSTTEST)
    add_subdirectory(apps/android/hosttest)
endif()

if(FINSTACK_BUILD_TOOLS)
    add_subdirectory(tools/finstack-cli)
endif()

if(FINSTACK_BUILD_TESTS)
    add_subdirectory(tests)
endif()
