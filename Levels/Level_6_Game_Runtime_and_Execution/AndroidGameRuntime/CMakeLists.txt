cmake_minimum_required(VERSION 3.22)
project(GPlatformAndroidGameRuntime LANGUAGES CXX)

include(CTest)

add_library(GPlatformAndroidLifecycle INTERFACE)
target_include_directories(GPlatformAndroidLifecycle INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(GPlatformAndroidLifecycle INTERFACE cxx_std_20)

add_library(GPlatformAndroidHostCoordinator INTERFACE)
target_link_libraries(GPlatformAndroidHostCoordinator INTERFACE GPlatformAndroidLifecycle)

set(_gplatform_level5_root "${CMAKE_CURRENT_SOURCE_DIR}/../../Level_5_Rendering_and_3D_Engine")
set(_gplatform_level2_android_root "${CMAKE_CURRENT_SOURCE_DIR}/../../Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/native")
target_include_directories(GPlatformAndroidHostCoordinator INTERFACE
    "${_gplatform_level5_root}/VulkanBackend/include"
    "${_gplatform_level5_root}/ShaderPipeline/Android"
    "${_gplatform_level2_android_root}/include")
target_compile_features(GPlatformAndroidHostCoordinator INTERFACE cxx_std_20)
if(TARGET GPlatformAndroidGraphicsBackend)
    target_link_libraries(GPlatformAndroidHostCoordinator INTERFACE GPlatformAndroidGraphicsBackend)
endif()

if(BUILD_TESTING)
    add_subdirectory(Tests)
endif()
