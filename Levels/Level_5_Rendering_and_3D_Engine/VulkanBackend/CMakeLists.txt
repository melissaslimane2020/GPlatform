cmake_minimum_required(VERSION 3.22.1)
project(GPlatformAndroidGraphicsBackend LANGUAGES CXX)
include(GNUInstallDirs)

if(NOT ANDROID)
    message(FATAL_ERROR "VulkanBackend Android target requires the Android NDK toolchain.")
endif()

find_library(GPLATFORM_VULKAN_LIBRARY vulkan REQUIRED)
find_library(GPLATFORM_ANDROID_LIBRARY android REQUIRED)
find_library(GPLATFORM_EGL_LIBRARY EGL REQUIRED)
find_library(GPLATFORM_GLES_LIBRARY GLESv3 REQUIRED)

add_library(GPlatformAndroidGraphicsBackend SHARED
    AndroidGraphicsBackend.cpp
    AndroidGraphicsBackendC.cpp
    Resources/VulkanMeshResources.cpp)
set_target_properties(GPlatformAndroidGraphicsBackend PROPERTIES
    OUTPUT_NAME gplatform_renderer
    POSITION_INDEPENDENT_CODE ON)
target_include_directories(GPlatformAndroidGraphicsBackend PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../ShaderPipeline/Android")
target_compile_features(GPlatformAndroidGraphicsBackend PUBLIC cxx_std_20)
target_link_libraries(GPlatformAndroidGraphicsBackend PUBLIC
    ${GPLATFORM_VULKAN_LIBRARY}
    ${GPLATFORM_ANDROID_LIBRARY}
    ${GPLATFORM_EGL_LIBRARY}
    ${GPLATFORM_GLES_LIBRARY})
target_compile_definitions(GPlatformAndroidGraphicsBackend PRIVATE VK_USE_PLATFORM_ANDROID_KHR)
option(GPLATFORM_ANDROID_TRACE_INSTRUMENTATION
    "Enable bounded Android system-trace sections in the Profile renderer build" OFF)
if(GPLATFORM_ANDROID_TRACE_INSTRUMENTATION)
    target_compile_definitions(GPlatformAndroidGraphicsBackend PRIVATE GPLATFORM_GPU_PROFILING=1)
endif()
target_compile_options(GPlatformAndroidGraphicsBackend PRIVATE -Wall -Wextra -Wpedantic)

target_link_options(GPlatformAndroidGraphicsBackend PRIVATE "-Wl,-z,max-page-size=16384")

include(CTest)
if(BUILD_TESTING)
    add_executable(GPlatformAndroidVulkanValidationContractTests
        Tests/VulkanValidationContractTests.cpp)
    target_link_libraries(GPlatformAndroidVulkanValidationContractTests
        PRIVATE GPlatformAndroidGraphicsBackend)
    target_compile_features(GPlatformAndroidVulkanValidationContractTests PRIVATE cxx_std_20)
    target_compile_options(GPlatformAndroidVulkanValidationContractTests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME GPlatform.AndroidVulkanValidationContract
        COMMAND GPlatformAndroidVulkanValidationContractTests)
    set_tests_properties(GPlatform.AndroidVulkanValidationContract PROPERTIES
        LABELS "android;vulkan;opengles;shader;validation;abi;contract" TIMEOUT 30)
endif()

install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/../ShaderPipeline/Android/AndroidShaderVariantSelector.hpp"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform/Renderer/Shaders/Android")

install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/../ShaderPipeline/schema/gplatform-shader-interface-contract.v1.schema.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/GPlatform/ShaderPipeline/schema")
