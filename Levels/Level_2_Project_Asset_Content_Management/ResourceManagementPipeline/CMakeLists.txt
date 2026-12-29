# ResourceManagementPipeline owns runtime resource caching and snapshot dependency loading.
add_library(GPlatformResourceManagementPipelineObjects OBJECT
    src/ResourceRuntimeCache.cpp
    src/SnapshotAssetLoader.cpp
    src/SnapshotAssetDependencyGraph.cpp
)
gplatform_configure_runtime_object(GPlatformResourceManagementPipelineObjects)
target_include_directories(GPlatformResourceManagementPipelineObjects PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_4_3D_Content_Creation_and_Editing/MeshSerialization/include"
)
target_sources(GPlatformRuntime PRIVATE $<TARGET_OBJECTS:GPlatformResourceManagementPipelineObjects>)
