# firefin-sidecar: the PC companion (docs/sidecar.md). One program: an HTTP server on 127.0.0.1:8097 with the DJ's
# voices (Kokoro through ONNX Runtime), its lines (llama.cpp), the sound map and taste sync.
#
# ONNX Runtime comes from FIREFIN_ONNXRUNTIME_ROOT (its include/ and lib/); without it the voices answer 503.

# Everything but the server, shared with sidecar-check (which compares the models with export_models.py's outputs).
add_library(sidecar_lib STATIC
    src/voices.cpp
    src/phonemes.cpp
    src/audio.cpp
    src/onnx.cpp
    src/tokenizer.cpp
    src/dsp.cpp
    src/clap.cpp
    src/separator.cpp
    src/media.cpp
    src/soundmap.cpp
    src/karaoke.cpp
)
target_compile_features(sidecar_lib PUBLIC cxx_std_20)
target_include_directories(sidecar_lib PUBLIC
    ${PROJECT_SOURCE_DIR}/core/third_party
    ${PROJECT_SOURCE_DIR}/core/third_party/httplib
    ${PROJECT_SOURCE_DIR}/core/third_party/sqlite)
find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SIDECAR_FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libswresample libavutil)
target_link_libraries(sidecar_lib PUBLIC firefin_sqlite Threads::Threads PkgConfig::SIDECAR_FFMPEG)

set(FIREFIN_ONNXRUNTIME_ROOT "" CACHE PATH "ONNX Runtime (include/ and lib/) for the Sidecar's models")
if(FIREFIN_ONNXRUNTIME_ROOT)
    find_library(_ort onnxruntime PATHS ${FIREFIN_ONNXRUNTIME_ROOT}/lib NO_DEFAULT_PATH REQUIRED)
    target_include_directories(sidecar_lib PUBLIC ${FIREFIN_ONNXRUNTIME_ROOT}/include)
    target_link_libraries(sidecar_lib PUBLIC ${_ort})
    target_compile_definitions(sidecar_lib PUBLIC SIDECAR_HAS_ONNX=1)
endif()
if(NOT MSVC)
    target_compile_options(sidecar_lib PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

add_executable(firefin-sidecar src/main.cpp src/server.cpp src/chatterbox.cpp)
target_link_libraries(firefin-sidecar PRIVATE sidecar_lib)
add_executable(sidecar-check src/check.cpp)
target_link_libraries(sidecar-check PRIVATE sidecar_lib)
if(FIREFIN_ONNXRUNTIME_ROOT)
    # ONNX Runtime where it is now, and where install.sh's copy in ~/.local/bin finds it in the data folder
    # (~/.local/share/firefin-sidecar/onnxruntime), so the program still starts after that folder has moved.
    set_target_properties(firefin-sidecar sidecar-check PROPERTIES
        BUILD_RPATH "${FIREFIN_ONNXRUNTIME_ROOT}/lib;\$ORIGIN/../share/firefin-sidecar/onnxruntime/lib")
endif()
if(NOT MSVC)
    target_compile_options(firefin-sidecar PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()
