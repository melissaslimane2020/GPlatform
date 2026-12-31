# Test targets owned by Level_3_3D_World_and_Scenes / WorldRuntimeManagement; included only by the repository test configuration.

    add_executable(GPlatformWorldLifecycleTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldRuntimeManagement/tests/WorldLifecycleTests.cpp
    )
    target_compile_definitions(GPlatformWorldLifecycleTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformWorldLifecycleTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformWorldLifecycleTests PRIVATE GPlatformRuntime)
    if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
        target_compile_options(GPlatformWorldLifecycleTests PRIVATE /fsanitize=address)
        target_link_options(GPlatformWorldLifecycleTests PRIVATE /fsanitize=address)
    endif()
    add_test(NAME GPlatform.WorldLifecycle COMMAND GPlatformWorldLifecycleTests)

    add_executable(GPlatformMultiWorldManagerTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldRuntimeManagement/tests/MultiWorldManagerTests.cpp
    )
    target_compile_definitions(GPlatformMultiWorldManagerTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformMultiWorldManagerTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformMultiWorldManagerTests PRIVATE GPlatformRuntime)
    if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
        target_compile_options(GPlatformMultiWorldManagerTests PRIVATE /fsanitize=address)
        target_link_options(GPlatformMultiWorldManagerTests PRIVATE /fsanitize=address)
    endif()
    add_test(NAME GPlatform.MultiWorldManager COMMAND GPlatformMultiWorldManagerTests)
    set_tests_properties(GPlatform.MultiWorldManager PROPERTIES LABELS "world;multi-world;integration" TIMEOUT 60)

    add_executable(GPlatformWorldIntegrationStressTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldRuntimeManagement/tests/WorldIntegrationStressTests.cpp
    )
    target_compile_definitions(GPlatformWorldIntegrationStressTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformWorldIntegrationStressTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformWorldIntegrationStressTests PRIVATE GPlatformRuntime GPlatformWorldStreaming)
    target_include_directories(GPlatformWorldIntegrationStressTests PRIVATE
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldStreaming/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldStreaming/SpatialIndex/include"
    )
    if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
        target_compile_options(GPlatformWorldIntegrationStressTests PRIVATE /fsanitize=address)
        target_link_options(GPlatformWorldIntegrationStressTests PRIVATE /fsanitize=address)
    endif()
    add_test(NAME GPlatform.WorldIntegrationStress COMMAND GPlatformWorldIntegrationStressTests)
    set_tests_properties(GPlatform.WorldIntegrationStress PROPERTIES
        LABELS "world;integration;stress;concurrency" TIMEOUT 180)
