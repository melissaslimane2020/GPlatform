add_library(GPlatformDependencyExtraction STATIC
    src/DependencyExtractorRegistry.cpp
    src/DependencyExtractionService.cpp
)
target_include_directories(GPlatformDependencyExtraction PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include
)
target_compile_features(GPlatformDependencyExtraction PUBLIC cxx_std_20)
target_compile_definitions(GPlatformDependencyExtraction PRIVATE GPLATFORM_HAS_ASSIMP=1 WIN32_LEAN_AND_MEAN NOMINMAX)
find_package(assimp CONFIG REQUIRED)
if(TARGET assimp::assimp)
    target_link_libraries(GPlatformDependencyExtraction PRIVATE assimp::assimp)
elseif(TARGET assimp)
    target_link_libraries(GPlatformDependencyExtraction PRIVATE assimp)
else()
    message(FATAL_ERROR "Assimp was found but exported neither assimp::assimp nor assimp target.")
endif()
if(MSVC)
    target_compile_options(GPlatformDependencyExtraction PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
endif()
