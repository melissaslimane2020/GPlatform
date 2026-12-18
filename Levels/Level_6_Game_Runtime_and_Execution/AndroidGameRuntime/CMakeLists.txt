cmake_minimum_required(VERSION 3.22)
project(GPlatformAndroidGameRuntime LANGUAGES CXX)

include(CTest)

add_library(GPlatformAndroidLifecycle INTERFACE)
target_include_directories(GPlatformAndroidLifecycle INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(GPlatformAndroidLifecycle INTERFACE cxx_std_20)

add_library(GPlatformAndroidHostCoordinator INTERFACE)
target_link_libraries(GPlatformAndroidHostCoordinator INTERFACE GPlatformAndroidLifecycle)
if(TARGET GPlatformAndroidGraphicsBackend)
    target_link_libraries(GPlatformAndroidHostCoordinator INTERFACE GPlatformAndroidGraphicsBackend)
endif()

if(BUILD_TESTING)
    add_subdirectory(Tests)
endif()
