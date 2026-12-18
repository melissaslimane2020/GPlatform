cmake_minimum_required(VERSION 3.22.1)
project(GPlatformAndroidGame LANGUAGES C CXX)

if(NOT ANDROID)
    message(FATAL_ERROR "This template must be configured with the Android NDK CMake toolchain.")
endif()

set(ANDROID_NATIVE_APP_GLUE
    "${CMAKE_ANDROID_NDK}/sources/android/native_app_glue/android_native_app_glue.c")

if(NOT EXISTS "${ANDROID_NATIVE_APP_GLUE}")
    message(FATAL_ERROR "Android NDK native_app_glue was not found: ${ANDROID_NATIVE_APP_GLUE}")
endif()

add_library(android_native_app_glue STATIC "${ANDROID_NATIVE_APP_GLUE}")
target_include_directories(android_native_app_glue PUBLIC
    "${CMAKE_ANDROID_NDK}/sources/android/native_app_glue")

add_library(gplatform_android_game SHARED NativeActivity.cpp)
target_compile_features(gplatform_android_game PRIVATE cxx_std_20)
target_compile_options(gplatform_android_game PRIVATE
    -Wall -Wextra -Wpedantic -Werror)

target_link_libraries(gplatform_android_game PRIVATE
    android_native_app_glue
    android
    log)
