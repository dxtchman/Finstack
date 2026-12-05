# finstack-sidecar: the PC companion (docs/sidecar.md). One program: an HTTP server on 127.0.0.1:8097 with the DJ's
# voices (Kokoro through ONNX Runtime), its lines (llama.cpp), the sound map and taste sync.
#
# ONNX Runtime comes from FINSTACK_ONNXRUNTIME_ROOT (its include/ and lib/); without it the voices answer 503.

add_executable(finstack-sidecar
    src/main.cpp
    src/server.cpp
    src/voices.cpp
    src/phonemes.cpp
    src/audio.cpp
)
target_compile_features(finstack-sidecar PRIVATE cxx_std_20)
target_include_directories(finstack-sidecar PRIVATE
    ${PROJECT_SOURCE_DIR}/core/third_party
    ${PROJECT_SOURCE_DIR}/core/third_party/httplib)
find_package(Threads REQUIRED)
target_link_libraries(finstack-sidecar PRIVATE finstack_sqlite Threads::Threads)

set(FINSTACK_ONNXRUNTIME_ROOT "" CACHE PATH "ONNX Runtime (include/ and lib/) for the Sidecar's voices")
if(FINSTACK_ONNXRUNTIME_ROOT)
    find_library(_ort onnxruntime PATHS ${FINSTACK_ONNXRUNTIME_ROOT}/lib NO_DEFAULT_PATH REQUIRED)
    target_include_directories(finstack-sidecar PRIVATE ${FINSTACK_ONNXRUNTIME_ROOT}/include)
    target_link_libraries(finstack-sidecar PRIVATE ${_ort})
    target_compile_definitions(finstack-sidecar PRIVATE SIDECAR_HAS_ONNX=1)
    set_target_properties(finstack-sidecar PROPERTIES BUILD_RPATH ${FINSTACK_ONNXRUNTIME_ROOT}/lib)
endif()
if(NOT MSVC)
    target_compile_options(finstack-sidecar PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()
