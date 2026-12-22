# Android native build graph for GPlatform.
#
# This entry point deliberately builds game-side native modules only. It does not
# configure the Windows Studio/editor executable and does not fabricate a Level 6
# runtime shared library that the engine session has not implemented yet.

if(NOT ANDROID)
    message(FATAL_ERROR "GPlatform Android native targets require the Android NDK toolchain.")
endif()

if(NOT CMAKE_ANDROID_NDK OR NOT IS_DIRECTORY "${CMAKE_ANDROID_NDK}")
    message(FATAL_ERROR "CMAKE_ANDROID_NDK is unavailable. Configure with the official NDK android.toolchain.cmake or chainload it through vcpkg.")
endif()

set(_gplatform_ndk_toolchain "${CMAKE_ANDROID_NDK}/build/cmake/android.toolchain.cmake")
if(NOT EXISTS "${_gplatform_ndk_toolchain}")
    message(FATAL_ERROR "The official NDK CMake toolchain file is missing: ${_gplatform_ndk_toolchain}")
endif()

# With vcpkg, the NDK toolchain is chainloaded; otherwise it is CMAKE_TOOLCHAIN_FILE.
set(_gplatform_active_toolchain "${CMAKE_TOOLCHAIN_FILE}")
if(VCPKG_CHAINLOAD_TOOLCHAIN_FILE)
    set(_gplatform_active_toolchain "${VCPKG_CHAINLOAD_TOOLCHAIN_FILE}")
endif()
if(NOT _gplatform_active_toolchain)
    message(FATAL_ERROR "The active CMake toolchain file is not set.")
endif()
file(REAL_PATH "${_gplatform_active_toolchain}" _gplatform_active_toolchain_real)
file(REAL_PATH "${_gplatform_ndk_toolchain}" _gplatform_expected_toolchain_real)
if(NOT _gplatform_active_toolchain_real STREQUAL _gplatform_expected_toolchain_real)
    message(FATAL_ERROR
        "GPlatform requires the official NDK toolchain file. Active: ${_gplatform_active_toolchain_real}; expected: ${_gplatform_expected_toolchain_real}.")
endif()
if(NOT ANDROID_STL STREQUAL "c++_shared" OR NOT CMAKE_ANDROID_STL_TYPE STREQUAL "c++_shared")
    message(FATAL_ERROR "GPlatform Android native targets require the unified c++_shared runtime policy.")
endif()

file(READ "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/toolchain/android-toolchain.lock.json" _gplatform_android_lock)
string(JSON _gplatform_expected_ndk GET "${_gplatform_android_lock}" ndk version)
string(JSON _gplatform_expected_cmake GET "${_gplatform_android_lock}" cmake version)
file(STRINGS "${CMAKE_ANDROID_NDK}/source.properties" _gplatform_ndk_revision_line REGEX "^Pkg\\.Revision *= *")
if(NOT _gplatform_ndk_revision_line MATCHES "=[ ]*${_gplatform_expected_ndk}([ ]*$)")
    message(FATAL_ERROR
        "Android NDK revision mismatch. Lock requires ${_gplatform_expected_ndk}; found '${_gplatform_ndk_revision_line}'.")
endif()
if(NOT CMAKE_VERSION VERSION_EQUAL _gplatform_expected_cmake)
    message(FATAL_ERROR
        "GPlatform Android native build requires locked CMake ${_gplatform_expected_cmake}; current CMake is ${CMAKE_VERSION}.")
endif()
if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "Android native C++ compilation must use the NDK Clang compiler.")
endif()

if(DEFINED ANDROID_ABI)
    set(_gplatform_android_abi "${ANDROID_ABI}")
else()
    set(_gplatform_android_abi "${CMAKE_ANDROID_ARCH_ABI}")
endif()
set(_gplatform_supported_abis arm64-v8a x86_64)
if(NOT _gplatform_android_abi IN_LIST _gplatform_supported_abis)
    message(FATAL_ERROR
        "Unsupported Android ABI '${_gplatform_android_abi}'. Supported production/QA ABIs: ${_gplatform_supported_abis}.")
endif()

# Static native dependencies may be linked into Android shared libraries; set PIC
# before creating any of those targets, including Level 1's static JobSystem.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Level 1's job scheduler is a platform-neutral C++20 subsystem. It is a real
# dependency for asynchronous scene/content loading and is compiled by NDK Clang.
add_subdirectory(
    "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/JobSystem"
    "${CMAKE_CURRENT_BINARY_DIR}/Level_1_JobSystem")

# Level 7 is built from its existing owner modules. The audio workstation UI is
# intentionally excluded from this game-side native build.
set(GPLATFORM_AUDIO_ONLY_BUILD ON)
set(GPLATFORM_AUDIO_BUILD_TESTS OFF)
set(BUILD_TESTING OFF)

add_subdirectory(
    "${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation"
    "${CMAKE_CURRENT_BINARY_DIR}/Level_7_Audio")
add_subdirectory(
    "${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/VulkanBackend"
    "${CMAKE_CURRENT_BINARY_DIR}/Level_5_AndroidRenderer")
add_subdirectory(
    "${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/OpenGLESBackend"
    "${CMAKE_CURRENT_BINARY_DIR}/Level_5_OpenGLESRenderer")
# Localization is a game/runtime service owned by Level 6. Build the same
# implementation used by desktop games and Studio, rather than introducing an
# Android-only translation implementation.
add_subdirectory(
    "${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/LocalizationRuntime"
    "${CMAKE_CURRENT_BINARY_DIR}/Level_6_LocalizationRuntime")

add_subdirectory(
    "${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime"
    "${CMAKE_CURRENT_BINARY_DIR}/Level_6_AndroidRuntime")

# Level 2 owns Android AssetManager access. Compile its existing provider source
# with the same NDK/API/ABI instead of introducing a second asset implementation.
add_library(GPlatformAndroidAssetProvider STATIC
    "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/native/AndroidAssetProvider.cpp")
target_include_directories(GPlatformAndroidAssetProvider PUBLIC
    "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/native/include")
target_compile_features(GPlatformAndroidAssetProvider PUBLIC cxx_std_20)
target_link_libraries(GPlatformAndroidAssetProvider PUBLIC android)
set_target_properties(GPlatformAndroidAssetProvider PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_options(GPlatformAndroidAssetProvider PRIVATE -Wall -Wextra -Wpedantic)

# Consumers can link this interface to obtain the real Level 1/5/6/7/2 native
# components. Level 6 remains an interface contract until a concrete engine-session
# adapter is implemented; it is not reported as a runtime .so artifact.
add_library(GPlatformAndroidNative INTERFACE)
add_library(GPlatform::AndroidNative ALIAS GPlatformAndroidNative)
target_link_libraries(GPlatformAndroidNative INTERFACE
    GPlatformJobSystem
    GPlatformAndroidGraphicsBackend
    GPlatformOpenGLESBackend
    GPlatformAndroidHostCoordinator
    GPlatformAndroidAudio
    GPlatformAndroidAssetProvider
    GPlatformLocalizationRuntime)

add_custom_target(GPlatformAndroidNativeArtifacts
    DEPENDS
        GPlatformJobSystem
        GPlatformAndroidGraphicsBackend
        GPlatformOpenGLESBackend
        GPlatformAndroidAudio
        GPlatformAndroidAssetProvider
        GPlatformLocalizationRuntime)

message(STATUS "GPlatform Android native build: ABI=${_gplatform_android_abi}; NDK=${_gplatform_expected_ndk}; CMake=${CMAKE_VERSION}; STL=c++_shared")
