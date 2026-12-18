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
