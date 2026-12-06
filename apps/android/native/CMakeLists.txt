# libfirefin.so: the Firefin core for the Android app, reached from Kotlin through JNI
# (app/src/main/java/com/andy/firefin/core/FirefinNative.kt loads it with System.loadLibrary("firefin")).
#
# The top-level CMakeLists adds this folder when building for Android. Only the JNI entry points are exported:
# the core, SQLite, the Sonica engine and the C++ runtime stay inside the library.

add_library(firefin SHARED jni/firefin_jni.cpp)
target_link_libraries(firefin PRIVATE firefin::core log)
set_target_properties(firefin PROPERTIES
    OUTPUT_NAME firefin
    C_VISIBILITY_PRESET hidden
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/jni/exports.map")
target_compile_options(firefin PRIVATE -Wall -Wextra -Wshadow -Wno-unused-parameter -ffunction-sections -fdata-sections)
target_link_options(firefin PRIVATE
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
