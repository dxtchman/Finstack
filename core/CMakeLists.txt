# The Firefin core: the same C++ on every platform.
#
#   firefin_sqlite   SQLite (vendored amalgamation, public domain)
#   firefin_core     the core: command bus, connectors, database, themes; links the Sonica engine
#
# Platforms reach it through include/firefin/firefin.h.

add_library(firefin_warnings INTERFACE)
if(MSVC)
    target_compile_options(firefin_warnings INTERFACE /W4 /permissive- /utf-8)
else()
    target_compile_options(firefin_warnings INTERFACE -Wall -Wextra -Wshadow -Wno-unused-parameter)
endif()

# ---- SQLite
add_library(firefin_sqlite STATIC third_party/sqlite/sqlite3.c)
target_include_directories(firefin_sqlite PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sqlite)
target_compile_definitions(firefin_sqlite PRIVATE
    SQLITE_THREADSAFE=1
    SQLITE_DEFAULT_FOREIGN_KEYS=1
    SQLITE_DQS=0
    SQLITE_OMIT_DEPRECATED
    SQLITE_OMIT_LOAD_EXTENSION
    SQLITE_ENABLE_FTS5
    SQLITE_ENABLE_JSON1)
set_target_properties(firefin_sqlite PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)
if(NOT WIN32)
    find_package(Threads REQUIRED)
    target_link_libraries(firefin_sqlite PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
endif()
if(MSVC)
    target_compile_options(firefin_sqlite PRIVATE /w)
else()
    target_compile_options(firefin_sqlite PRIVATE -w)
endif()

# ---- the built-in themes, compiled in from themes/*.json
set(_ff_themes cinema glass wave)
set(_ff_theme_cpp "${CMAKE_CURRENT_BINARY_DIR}/generated/themes_data.cpp")
set(_ff_theme_src "// Generated from themes/*.json by core/CMakeLists.txt. Do not edit.\nnamespace firefin::generated {\nextern const char* const kThemeSources[];\nextern const int kThemeCount;\nconst char* const kThemeSources[] = {\n")
set(_ff_theme_files "")
foreach(_t IN LISTS _ff_themes)
    set(_f "${PROJECT_SOURCE_DIR}/themes/${_t}.json")
    file(READ "${_f}" _json)
    string(APPEND _ff_theme_src "R\"FFTHEME(${_json})FFTHEME\",\n")
    list(APPEND _ff_theme_files "${_f}")
endforeach()
list(LENGTH _ff_themes _ff_theme_count)
string(APPEND _ff_theme_src "};\nconst int kThemeCount = ${_ff_theme_count};\n} // namespace firefin::generated\n")
file(CONFIGURE OUTPUT "${_ff_theme_cpp}" CONTENT "${_ff_theme_src}" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_ff_theme_files})

# ---- version
configure_file(include/firefin/version.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/firefin/version.hpp" @ONLY)

# ---- the core
add_library(firefin_core STATIC
    src/c_api.cpp
    src/connect.cpp
    src/connect_commands.cpp
    src/core.cpp
    src/database.cpp
    src/http.cpp
    src/http_builtin.cpp
    src/jellyfin.cpp
    src/subsonic.cpp
    src/plex.cpp
    src/lyrics.cpp
    src/palette.cpp
    src/dj.cpp
    src/deck.cpp
    src/deck_commands.cpp
    src/deck_controls.cpp
    src/deck_sets.cpp
    src/viz.cpp
    src/autoeq.cpp
    src/mixes.cpp
    src/listen_stats.cpp
    src/quick_movie.cpp
    src/sonic.cpp
    src/prompt_mix.cpp
    src/genre_families.cpp
    src/taste_picker.cpp
    src/room_tune.cpp
    src/radio.cpp
    src/media.cpp
    src/media_commands.cpp
    src/dj_clips.cpp
    src/music_commands.cpp
    src/music_library.cpp
    src/music_player.cpp
    src/music_queue.cpp
    src/stream.cpp
    src/log.cpp
    src/model.cpp
    src/theme.cpp
    src/updates.cpp
    src/url.cpp
    src/video_commands.cpp
    src/video_player.cpp
    "${_ff_theme_cpp}"
)
add_library(firefin::core ALIAS firefin_core)
target_include_directories(firefin_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_BINARY_DIR}/generated
)
target_include_directories(firefin_core SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
target_compile_features(firefin_core PUBLIC cxx_std_20)
target_link_libraries(firefin_core PUBLIC firefin_sqlite sonica::engine PRIVATE firefin_warnings)
set_target_properties(firefin_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

# ---- libmpv, for the video player: the Android build's from FIREFIN_MEDIA_ROOT, elsewhere pkg-config's
if(FIREFIN_WITH_MEDIA)
    if(FIREFIN_MEDIA_ROOT)
        add_library(firefin_mpv SHARED IMPORTED)
        set_target_properties(firefin_mpv PROPERTIES
            IMPORTED_LOCATION "${FIREFIN_MEDIA_ROOT}/lib/libmpv.so"
            INTERFACE_INCLUDE_DIRECTORIES "${FIREFIN_MEDIA_ROOT}/include")
        target_link_libraries(firefin_core PUBLIC firefin_mpv)
    else()
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(FIREFIN_MPV REQUIRED IMPORTED_TARGET mpv)
        target_link_libraries(firefin_core PUBLIC PkgConfig::FIREFIN_MPV)
        # Homebrew's pkg-config leaves out its own lib folder as a "system" one, so the target can come out without
        # the library: name it outright.
        if(APPLE)
            find_library(FIREFIN_MPV_LIBRARY mpv HINTS ${FIREFIN_MPV_LIBRARY_DIRS} /opt/homebrew/lib /usr/local/lib)
            if(FIREFIN_MPV_LIBRARY)
                target_link_libraries(firefin_core PUBLIC ${FIREFIN_MPV_LIBRARY})
            endif()
        endif()
    endif()
    target_compile_definitions(firefin_core PUBLIC FIREFIN_HAS_MPV=1)
endif()

if(FIREFIN_WITH_HTTPLIB)
    target_compile_definitions(firefin_core PRIVATE FIREFIN_HAS_HTTPLIB=1 CPPHTTPLIB_OPENSSL_SUPPORT=1)
    target_include_directories(firefin_core SYSTEM PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/httplib)
    target_link_libraries(firefin_core PRIVATE OpenSSL::SSL OpenSSL::Crypto)
    if(WIN32)
        target_link_libraries(firefin_core PRIVATE ws2_32 crypt32)
    elseif(APPLE)
        target_link_libraries(firefin_core PRIVATE "-framework CoreFoundation" "-framework Security")
    endif()
endif()
