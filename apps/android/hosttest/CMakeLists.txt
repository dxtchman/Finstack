# libfirefin built for this computer's JVM, so run.sh can check the JNI layer without a phone.
find_package(JNI REQUIRED)
add_library(firefin SHARED ../native/jni/firefin_jni.cpp log_stub.c)
target_include_directories(firefin PRIVATE ${JNI_INCLUDE_DIRS} ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(firefin PRIVATE firefin::core)
set_target_properties(firefin PROPERTIES C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_options(firefin PRIVATE
        "LINKER:--version-script=${CMAKE_CURRENT_SOURCE_DIR}/../native/jni/exports.map"
        "LINKER:--exclude-libs,ALL"
        "LINKER:--no-undefined")
endif()
