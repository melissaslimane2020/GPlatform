if(NOT GPLATFORM_BUILD_TESTS)
    return()
endif()

add_executable(GPlatformAssetCookingTests
    AssetCookerTests.cpp
)
target_link_libraries(GPlatformAssetCookingTests PRIVATE GPlatformRuntime)
target_compile_options(GPlatformAssetCookingTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
add_test(NAME GPlatform.AssetCooking.PackageExtraction COMMAND GPlatformAssetCookingTests)
set_tests_properties(GPlatform.AssetCooking.PackageExtraction PROPERTIES
    LABELS "asset-cooking;package;security;integration"
    TIMEOUT 30
)

add_executable(GPlatformMaterialCookerTests
    ../3D/MaterialCooker/tests/MaterialCookerTests.cpp
)
target_link_libraries(GPlatformMaterialCookerTests PRIVATE GPlatformRuntime)
target_include_directories(GPlatformMaterialCookerTests PRIVATE
    "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetCooking/3D/MaterialCooker/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/include"
)
target_compile_options(GPlatformMaterialCookerTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
add_test(NAME GPlatform.AssetCooking.MaterialCooker COMMAND GPlatformMaterialCookerTests)
set_tests_properties(GPlatform.AssetCooking.MaterialCooker PROPERTIES
    LABELS "asset-cooking;3d;material;pbr;serialization"
    TIMEOUT 30
)

add_executable(GPlatformSkeletonCookerTests
    ../3D/SkeletonCooker/tests/SkeletonCookerTests.cpp
)
target_link_libraries(GPlatformSkeletonCookerTests PRIVATE GPlatformRuntime)
target_include_directories(GPlatformSkeletonCookerTests PRIVATE
    "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetCooking/3D/SkeletonCooker/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/include"
)
target_compile_options(GPlatformSkeletonCookerTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
add_test(NAME GPlatform.AssetCooking.SkeletonCooker COMMAND GPlatformSkeletonCookerTests)
set_tests_properties(GPlatform.AssetCooking.SkeletonCooker PROPERTIES
    LABELS "asset-cooking;3d;skeleton;skinning;serialization"
    TIMEOUT 30
)

add_executable(GPlatformLODCookerTests
    ../3D/LODCooker/tests/LODCookerTests.cpp
)
target_link_libraries(GPlatformLODCookerTests PRIVATE GPlatformRuntime)
target_include_directories(GPlatformLODCookerTests PRIVATE
    "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetCooking/3D/LODCooker/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/include"
)
target_compile_options(GPlatformLODCookerTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
add_test(NAME GPlatform.AssetCooking.LODCooker COMMAND GPlatformLODCookerTests)
set_tests_properties(GPlatform.AssetCooking.LODCooker PROPERTIES
    LABELS "asset-cooking;3d;lod;mesh-simplification;serialization"
    TIMEOUT 30
)
