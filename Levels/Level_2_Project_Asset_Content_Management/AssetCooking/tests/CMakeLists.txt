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
