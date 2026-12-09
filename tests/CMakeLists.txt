# The core's tests (doctest). Sonica's sound tests are built from core/audio/tests.
add_executable(firefin_core_tests
    core/main.cpp
    core/unit_tests.cpp
    core/core_tests.cpp
    core/music_tests.cpp
    core/sonic_tests.cpp
    core/subsonic_tests.cpp
    core/plex_tests.cpp
    core/video_tests.cpp
    core/http_tests.cpp
    core/media_tests.cpp
    core/stream_tests.cpp
    core/taste_tests.cpp
    core/update_tests.cpp
    core/connect_tests.cpp
    core/deck_tests.cpp)
target_include_directories(firefin_core_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
target_link_libraries(firefin_core_tests PRIVATE firefin::core firefin_warnings)
target_compile_definitions(firefin_core_tests PRIVATE
    FIREFIN_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    FIREFIN_VERSION_STRING_FOR_TESTS="${PROJECT_VERSION}")
if(FIREFIN_WITH_HTTPLIB)
    target_compile_definitions(firefin_core_tests PRIVATE FIREFIN_HAS_HTTPLIB=1 CPPHTTPLIB_OPENSSL_SUPPORT=1)
    target_include_directories(firefin_core_tests SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/core/third_party/httplib)
    target_link_libraries(firefin_core_tests PRIVATE OpenSSL::SSL OpenSSL::Crypto)
    if(WIN32)
        target_link_libraries(firefin_core_tests PRIVATE ws2_32 crypt32)
    endif()
endif()
add_test(NAME firefin_core COMMAND firefin_core_tests)

# The Linux app's own update step (the AppImage replacing itself): plain C++ in apps/linux/src, checked here because
# these tests run without Qt.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_sources(firefin_core_tests PRIVATE linux/appimage_update_tests.cpp)
endif()
