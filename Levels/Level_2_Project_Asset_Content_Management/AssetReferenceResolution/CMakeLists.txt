# AssetReferenceResolution consumes AssetRegistry identity and owns resolution policy.
add_library(GPlatformAssetReferenceResolutionObjects OBJECT src/AssetReferenceResolver.cpp)
gplatform_configure_runtime_object(GPlatformAssetReferenceResolutionObjects)
target_include_directories(GPlatformAssetReferenceResolutionObjects PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include"
)
target_sources(GPlatformRuntime PRIVATE $<TARGET_OBJECTS:GPlatformAssetReferenceResolutionObjects>)
