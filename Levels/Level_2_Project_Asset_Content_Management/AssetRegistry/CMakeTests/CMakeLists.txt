# Test targets owned by Level_2_Project_Asset_Content_Management / AssetRegistry; included only by the repository test configuration.

    add_executable(GPlatformAssetRegistrySecurityTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/tests/AssetRegistrySecurityTests.cpp
    )
    target_include_directories(GPlatformAssetRegistrySecurityTests PRIVATE
        "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include"
    )
    target_compile_definitions(GPlatformAssetRegistrySecurityTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformAssetRegistrySecurityTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformAssetRegistrySecurityTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.AssetRegistrySecurity COMMAND GPlatformAssetRegistrySecurityTests)
