# libfinstack built for this computer's JVM, so run.sh can check the JNI layer without a phone.
find_package(JNI REQUIRED)
add_library(finstack SHARED ../native/jni/finstack_jni.cpp log_stub.c)
target_include_directories(finstack PRIVATE ${JNI_INCLUDE_DIRS} ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(finstack PRIVATE finstack::core)
set_target_properties(finstack PROPERTIES C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_options(finstack PRIVATE
        "LINKER:--version-script=${CMAKE_CURRENT_SOURCE_DIR}/../native/jni/exports.map"
        "LINKER:--exclude-libs,ALL"
        "LINKER:--no-undefined")
endif()
