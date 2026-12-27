cmake_minimum_required(VERSION 3.22.1)
project(bloodtv_jni C)

set(BLOODTV_CORE_LIB "${CMAKE_CURRENT_SOURCE_DIR}/../jniLibs/${ANDROID_ABI}/libbloodtv_core.so")

add_library(bloodtv_core SHARED IMPORTED)
set_target_properties(bloodtv_core PROPERTIES IMPORTED_LOCATION "${BLOODTV_CORE_LIB}")

add_library(bloodtv_jni SHARED bloodtv_jni.c)
target_include_directories(bloodtv_jni PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(bloodtv_jni bloodtv_core log)
