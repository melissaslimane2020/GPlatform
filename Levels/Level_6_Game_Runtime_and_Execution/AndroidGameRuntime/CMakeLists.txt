cmake_minimum_required(VERSION 3.22)
project(GPlatformAndroidGameRuntime LANGUAGES CXX)

include(CTest)

add_library(GPlatformAndroidLifecycle INTERFACE)
target_include_directories(GPlatformAndroidLifecycle INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(GPlatformAndroidLifecycle INTERFACE cxx_std_20)

if(BUILD_TESTING)
    add_subdirectory(Tests)
endif()
