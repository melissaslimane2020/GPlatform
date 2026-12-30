# Test targets owned by Level_2_Project_Asset_Content_Management / AssetImportPipeline; included only by the repository test configuration.

    add_executable(GPlatformAssetImportSecurityTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/tests/SecureAssetPathResolverTests.cpp
    )
    target_include_directories(GPlatformAssetImportSecurityTests PRIVATE
        "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_4_3D_Content_Creation_and_Editing/MeshSerialization/include"
    )
    target_compile_options(GPlatformAssetImportSecurityTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformAssetImportSecurityTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.AssetImportSecurity COMMAND GPlatformAssetImportSecurityTests)

    add_executable(GPlatformCIRFeatureRoundTripTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/tests/CIRImportServiceTests.cpp
    )
    target_include_directories(GPlatformCIRFeatureRoundTripTests PRIVATE
        "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/include"
    )
    target_compile_options(GPlatformCIRFeatureRoundTripTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformCIRFeatureRoundTripTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.CIRFeatureRoundTrip COMMAND GPlatformCIRFeatureRoundTripTests)
