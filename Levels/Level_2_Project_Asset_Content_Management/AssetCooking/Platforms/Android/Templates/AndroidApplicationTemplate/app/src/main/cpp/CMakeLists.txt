cmake_minimum_required(VERSION 3.22.1)
project(GPlatformAndroidGame LANGUAGES C CXX)

if(NOT ANDROID)
    message(FATAL_ERROR "The exported game template must be configured with the Android NDK CMake toolchain.")
endif()

# GameActivity 4.4.2 ships its native glue and prebuilt static library through
# the AAR's Prefab package. Do not mix it with NDK native_app_glue sources.
find_package(game-activity REQUIRED CONFIG)
find_package(GPlatformConfiguration REQUIRED CONFIG)

add_library(gplatform_android_game SHARED
    GameActivityHost.cpp
    GPlatformAndroidDiagnostics.cpp)
target_compile_features(gplatform_android_game PRIVATE cxx_std_20)
target_compile_options(gplatform_android_game PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(gplatform_android_game PRIVATE
    game-activity::game-activity_static
    GPlatform::Configuration
    android
    log)
