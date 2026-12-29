# AssetRegistry owns canonical project/asset identity and registry implementation.
add_library(GPlatformAssetRegistryObjects OBJECT src/AssetRegistry.cpp)
gplatform_configure_runtime_object(GPlatformAssetRegistryObjects)
target_include_directories(GPlatformAssetRegistryObjects PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/CoreEngineRuntime/include"
)
target_sources(GPlatformRuntime PRIVATE $<TARGET_OBJECTS:GPlatformAssetRegistryObjects>)
