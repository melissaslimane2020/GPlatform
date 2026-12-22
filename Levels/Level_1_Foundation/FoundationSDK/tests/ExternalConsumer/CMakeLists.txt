cmake_minimum_required(VERSION 3.25)

# GPlatform's supported MSVC package is built with the static CRT; the
# standalone consumer must select the same runtime before project() creates targets.
if(MSVC)
    cmake_policy(SET CMP0091 NEW)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

project(GPlatformFoundationSDKExternalConsumer LANGUAGES CXX)
find_package(GPlatformFoundationSDK 1 CONFIG REQUIRED)
if(NOT TARGET GPlatform::FoundationSDK)
    message(FATAL_ERROR "The installed package did not define GPlatform::FoundationSDK")
endif()
add_executable(gplatform_foundation_sdk_external_consumer main.cpp)
target_link_libraries(gplatform_foundation_sdk_external_consumer PRIVATE GPlatform::FoundationSDK)
target_compile_features(gplatform_foundation_sdk_external_consumer PRIVATE cxx_std_20)
