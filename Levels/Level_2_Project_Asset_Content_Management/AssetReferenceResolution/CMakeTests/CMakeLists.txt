# Test targets owned by AssetReferenceResolution.

    add_executable(GPlatformAssetReferenceResolutionTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetReferenceResolution/tests/AssetReferenceResolutionTests.cpp
    )
    target_compile_definitions(GPlatformAssetReferenceResolutionTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformAssetReferenceResolutionTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformAssetReferenceResolutionTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.AssetReferenceResolution COMMAND GPlatformAssetReferenceResolutionTests)
    set_tests_properties(GPlatform.AssetReferenceResolution PROPERTIES
        LABELS "assets;references;recovery;integration" TIMEOUT 60)
endif()


if(GPLATFORM_BUILD_TESTS)
endif()








if(GPLATFORM_BUILD_TESTS)
