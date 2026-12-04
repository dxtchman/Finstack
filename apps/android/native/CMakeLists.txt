# libfinstack.so: the Finstack core for the Android app, reached from Kotlin through JNI
# (app/src/main/java/com/andy/finstack/core/FinstackNative.kt loads it with System.loadLibrary("finstack")).
#
# The top-level CMakeLists adds this folder when building for Android. Only the JNI entry points are exported:
# the core, SQLite, the Sonica engine and the C++ runtime stay inside the library.

add_library(finstack SHARED jni/finstack_jni.cpp)
target_link_libraries(finstack PRIVATE finstack::core log)
set_target_properties(finstack PROPERTIES
    OUTPUT_NAME finstack
    C_VISIBILITY_PRESET hidden
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/jni/exports.map")
target_compile_options(finstack PRIVATE -Wall -Wextra -Wshadow -Wno-unused-parameter -ffunction-sections -fdata-sections)
target_link_options(finstack PRIVATE
    # Exports: the JNI functions only, and nothing from the static libraries linked in.
    "LINKER:--version-script=${CMAKE_CURRENT_SOURCE_DIR}/jni/exports.map"
    "LINKER:--exclude-libs,ALL"
    "LINKER:--gc-sections"
    # 16 KB pages: required on Android 15+ devices that use them.
    "LINKER:-z,max-page-size=16384"
    # Fail at build time, not on the phone, if anything is missing.
    "LINKER:--no-undefined"
    "LINKER:-z,relro"
    "LINKER:-z,now"
    "$<$<CONFIG:Release,MinSizeRel,RelWithDebInfo>:LINKER:--strip-all>")
