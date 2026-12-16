cmake_minimum_required(VERSION 3.25)

# Enable modern MSVC runtime selection before the first project() call.
cmake_policy(SET CMP0091 NEW)

project(GPlatform VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(GPLATFORM_AUDIO_ONLY_BUILD "Configure only the platform-independent GPlatform audio library" OFF)
option(GPLATFORM_AUDIO_BUILD_TESTS "Build standalone, device-independent audio tests" OFF)
option(GPLATFORM_BUILD_TESTS "Build GPlatform core and Level 1 foundation tests" OFF)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "GPlatform requires a 64-bit (x64/arm64) toolchain.")
endif()

# Audio is deliberately buildable without the Windows editor, renderer, or runtime.
# This mode is suitable for independent desktop/mobile toolchain builds.
if(GPLATFORM_AUDIO_ONLY_BUILD)
    add_subdirectory(audio)
    install(TARGETS GPlatformAudio ARCHIVE DESTINATION lib)
    install(DIRECTORY "${PROJECT_SOURCE_DIR}/include/GPlatform/Audio/"
        DESTINATION include/GPlatform/Audio)
    install(FILES
        "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/MemoryResources/include/GPlatform/Audio/FixedMemoryPool.hpp"
        DESTINATION include/GPlatform/Audio)
    return()
endif()

if(NOT WIN32)
    message(FATAL_ERROR "The GPlatform editor/player application currently requires Windows 10/11 x64. Use -DGPLATFORM_AUDIO_ONLY_BUILD=ON to build the cross-platform audio library independently.")
endif()

# Keep every engine, tool, and test target on the same CRT as static vcpkg libraries.
if(MSVC)
    set(GPLATFORM_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    set(CMAKE_MSVC_RUNTIME_LIBRARY "${GPLATFORM_MSVC_RUNTIME_LIBRARY}")
endif()

option(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(GPLATFORM_BUILD_STRESS_TESTS "Build opt-in runtime stress and lifecycle tests" OFF)
set(GPLATFORM_SANITIZER "NONE" CACHE STRING "Sanitizer profile: NONE or ADDRESS")
set_property(CACHE GPLATFORM_SANITIZER PROPERTY STRINGS NONE ADDRESS)
string(TOUPPER "${GPLATFORM_SANITIZER}" GPLATFORM_SANITIZER)

if(NOT GPLATFORM_SANITIZER STREQUAL "NONE" AND NOT GPLATFORM_SANITIZER STREQUAL "ADDRESS")
    message(FATAL_ERROR "Unsupported GPLATFORM_SANITIZER='${GPLATFORM_SANITIZER}'. Supported values: NONE, ADDRESS.")
endif()

if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
    if(NOT MSVC)
        message(FATAL_ERROR "The ADDRESS profile currently requires the supported MSVC toolchain.")
    endif()
    # MSVC AddressSanitizer requires the dynamic CRT; the default build remains /MT.
    set(GPLATFORM_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
    set(CMAKE_MSVC_RUNTIME_LIBRARY "${GPLATFORM_MSVC_RUNTIME_LIBRARY}")
endif()

# The audio library is a first-class target, not a private source file of Runtime.
add_subdirectory(audio)
add_subdirectory(Levels/Level_1_Foundation/EventBus)
add_subdirectory(GPlatform/Diagnostics)
add_subdirectory(src)

# Compose the Level 1 foundation after the runtime target has consumed its subsystem targets.
add_subdirectory(Levels/Level_1_Foundation/MemoryResources)
set(GPLATFORM_SUBSYSTEMS_BUILD_TESTS OFF CACHE BOOL "Build subsystem tests from their owning test configuration" FORCE)
add_subdirectory(GPlatform/Subsystems)
add_subdirectory(Levels/Level_1_Foundation)

# Make the shipped environment profiles available from the build/portable working directory.
file(COPY "${PROJECT_SOURCE_DIR}/Config/Profiles" DESTINATION "${PROJECT_BINARY_DIR}/Config")

if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
    foreach(target IN ITEMS GPlatformAudio GPlatformJobSystem GPlatformLevel1EventBus GPlatformCoreEngineRuntime GPlatformDiagnostics GPlatformRuntime GPlatformD3D11RenderCore GPlatformD3D11SceneRenderer GPlatformD3D11RuntimeRenderer GPlatform GPlatformPlayer GPlatformCooker)
        if(TARGET ${target})
            target_compile_options(${target} PRIVATE /fsanitize=address)
            get_target_property(target_type ${target} TYPE)
            if(target_type STREQUAL "EXECUTABLE")
                target_link_options(${target} PRIVATE /fsanitize=address)
            endif()
        endif()
    endforeach()
endif()

option(GPLATFORM_BUILD_TESTS "Build GPlatform core tests" OFF)

if(GPLATFORM_BUILD_TESTS)
    enable_testing()
