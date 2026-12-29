include(GNUInstallDirs)

add_library(GPlatformDependencyExtraction STATIC
    src/DependencyExtractorRegistry.cpp
    src/DependencyExtractionService.cpp
)
target_include_directories(GPlatformDependencyExtraction PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include>
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/CoreEngineRuntime/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/MediaMetadataExtraction/include>"
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
set_target_properties(GPlatformDependencyExtraction PROPERTIES
    EXPORT_NAME DependencyExtraction
)
target_compile_features(GPlatformDependencyExtraction PUBLIC cxx_std_20)
target_compile_definitions(GPlatformDependencyExtraction PRIVATE GPLATFORM_HAS_ASSIMP=1 WIN32_LEAN_AND_MEAN NOMINMAX)
find_package(assimp CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
if(TARGET assimp::assimp)
    target_link_libraries(GPlatformDependencyExtraction PRIVATE assimp::assimp nlohmann_json::nlohmann_json)
elseif(TARGET assimp)
    target_link_libraries(GPlatformDependencyExtraction PRIVATE assimp nlohmann_json::nlohmann_json)
else()
    message(FATAL_ERROR "Assimp was found but exported neither assimp::assimp nor assimp target.")
endif()
if(MSVC)
    target_compile_options(GPlatformDependencyExtraction PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
endif()


# Export the owner module's public headers with the runtime package.
install(DIRECTORY include/GPlatform/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/GPlatform
)
