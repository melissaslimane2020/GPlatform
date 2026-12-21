add_executable(GPlatformAndroidAssetApiAdapterTests
    AndroidAssetApiAdapterTests.cpp)
target_link_libraries(GPlatformAndroidAssetApiAdapterTests
    PRIVATE GPlatformAndroidHostCoordinator)
target_compile_features(GPlatformAndroidAssetApiAdapterTests PRIVATE cxx_std_20)
add_test(NAME GPlatformAndroidAssetApiAdapterTests
    COMMAND GPlatformAndroidAssetApiAdapterTests)
set_tests_properties(GPlatformAndroidAssetApiAdapterTests PROPERTIES
    LABELS "android;level2;level6;asset-provider;abi;contract" TIMEOUT 30)

add_executable(GPlatformAndroidRuntimeShaderManifestTests
    AndroidRuntimeShaderManifestTests.cpp)
target_link_libraries(GPlatformAndroidRuntimeShaderManifestTests
    PRIVATE GPlatformAndroidHostCoordinator)
target_compile_features(GPlatformAndroidRuntimeShaderManifestTests PRIVATE cxx_std_20)
add_test(NAME GPlatformAndroidRuntimeShaderManifestTests
    COMMAND GPlatformAndroidRuntimeShaderManifestTests)
set_tests_properties(GPlatformAndroidRuntimeShaderManifestTests PROPERTIES
    LABELS "android;vulkan;shader;level6;manifest;asset-loading;contract" TIMEOUT 30)

add_executable(GPlatformAndroidShaderArtifactLoaderTests
    AndroidShaderArtifactLoaderTests.cpp)
target_link_libraries(GPlatformAndroidShaderArtifactLoaderTests
    PRIVATE GPlatformAndroidHostCoordinator)
target_compile_features(GPlatformAndroidShaderArtifactLoaderTests PRIVATE cxx_std_20)
add_test(NAME GPlatformAndroidShaderArtifactLoaderTests
    COMMAND GPlatformAndroidShaderArtifactLoaderTests)
set_tests_properties(GPlatformAndroidShaderArtifactLoaderTests PROPERTIES
    LABELS "android;vulkan;shader;level6;asset-loading;contract" TIMEOUT 30)

add_executable(GPlatformAndroidLifecycleStateTests
    AndroidLifecycleStateTests.cpp)
target_link_libraries(GPlatformAndroidLifecycleStateTests
    PRIVATE GPlatformAndroidLifecycle)
add_test(NAME GPlatformAndroidLifecycleStateTests
    COMMAND GPlatformAndroidLifecycleStateTests)

add_executable(GPlatformAndroidHostCoordinatorTests
    AndroidHostCoordinatorTests.cpp)
target_link_libraries(GPlatformAndroidHostCoordinatorTests
    PRIVATE GPlatformAndroidHostCoordinator)
add_test(NAME GPlatformAndroidHostCoordinatorTests
    COMMAND GPlatformAndroidHostCoordinatorTests)

if(TARGET GPlatformAndroidGraphicsBackend)
    add_executable(GPlatformAndroidVulkanRendererHostAdapterTests
        AndroidVulkanRendererHostAdapterTests.cpp)
    target_link_libraries(GPlatformAndroidVulkanRendererHostAdapterTests
        PRIVATE GPlatformAndroidHostCoordinator)
    add_test(NAME GPlatformAndroidVulkanRendererHostAdapterTests
        COMMAND GPlatformAndroidVulkanRendererHostAdapterTests)
    set_tests_properties(GPlatformAndroidVulkanRendererHostAdapterTests PROPERTIES
        LABELS "android;vulkan;validation;level6;adapter" TIMEOUT 30)
endif()

add_executable(GPlatformAndroidAdsRuntimeTests
    AndroidAdsRuntimeTests.cpp)
target_link_libraries(GPlatformAndroidAdsRuntimeTests
    PRIVATE GPlatformAndroidHostCoordinator)
target_compile_features(GPlatformAndroidAdsRuntimeTests PRIVATE cxx_std_20)
add_test(NAME GPlatformAndroidAdsRuntimeTests
    COMMAND GPlatformAndroidAdsRuntimeTests)
set_tests_properties(GPlatformAndroidAdsRuntimeTests PROPERTIES
    LABELS "android;admob;ads;lifecycle;level6;contract" TIMEOUT 30)

add_executable(GPlatformAndroidAdsSessionTests
    AndroidAdsSessionTests.cpp)
target_link_libraries(GPlatformAndroidAdsSessionTests
    PRIVATE GPlatformAndroidHostCoordinator)
target_compile_features(GPlatformAndroidAdsSessionTests PRIVATE cxx_std_20)
add_test(NAME GPlatformAndroidAdsSessionTests
    COMMAND GPlatformAndroidAdsSessionTests)
set_tests_properties(GPlatformAndroidAdsSessionTests PROPERTIES
    LABELS "android;admob;ads;manifest;level6;session;integration-contract" TIMEOUT 30)

add_executable(GPlatformAndroidRewardServiceTests
    AndroidRewardServiceTests.cpp)
target_link_libraries(GPlatformAndroidRewardServiceTests
    PRIVATE GPlatformAndroidHostCoordinator)
target_compile_features(GPlatformAndroidRewardServiceTests PRIVATE cxx_std_20)
add_test(NAME GPlatformAndroidRewardServiceTests
    COMMAND GPlatformAndroidRewardServiceTests)
set_tests_properties(GPlatformAndroidRewardServiceTests PROPERTIES
    LABELS "android;admob;reward;ssv;persistence;level6;contract" TIMEOUT 30)
