# Test targets owned by Level_3_3D_World_and_Scenes / SceneManager; included only by the repository test configuration.

    add_executable(GPlatformScenePickingTests ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/tests/ScenePickingTests.cpp)
    target_include_directories(GPlatformScenePickingTests PRIVATE
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include"
    )
    target_compile_options(GPlatformScenePickingTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.ScenePicking COMMAND GPlatformScenePickingTests)

    add_executable(GPlatformSceneIntegrationStressTests ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/tests/SceneIntegrationStressTests.cpp)
    target_compile_definitions(GPlatformSceneIntegrationStressTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformSceneIntegrationStressTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformSceneIntegrationStressTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.SceneIntegrationStress COMMAND GPlatformSceneIntegrationStressTests)
    set_tests_properties(GPlatform.SceneIntegrationStress PROPERTIES LABELS "scene;integration;stress" TIMEOUT 120)

    # Performance measurements are not correctness tests and are built only on request.

    add_library(GPlatformSceneCommandProcessorTestSupport STATIC
        ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/src/Scene/SceneCommandProcessor.cpp
    )
    target_include_directories(GPlatformSceneCommandProcessorTestSupport PUBLIC
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/MemoryResources/include>"
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include>"
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/EventBus/include>"
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/CommandDependencyGraph/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/CommandPermissionSystem/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/CommandHistoryStore/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/EntityTargetResolution/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/TransactionalCommandExecution/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/ConditionalCommandExecution/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/include"
    )
    target_link_libraries(GPlatformSceneCommandProcessorTestSupport PUBLIC
        GPlatformConditionalCommandExecution
        GPlatformRuntime
        GPlatformLevel1EventBus
        EngineMemory::EngineMemory
    )
    target_compile_definitions(GPlatformSceneCommandProcessorTestSupport PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformSceneCommandProcessorTestSupport PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)

    add_executable(GPlatformSceneCommandParserTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/tests/SceneCommandParserTests.cpp
    )
    target_include_directories(GPlatformSceneCommandParserTests PRIVATE
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/MemoryResources/include>"
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/EventBus/include>"
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include>"
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/CommandHistoryStore/include>"
        
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/CommandDependencyGraph/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/CommandPermissionSystem/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/EntityTargetResolution/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/TransactionalCommandExecution/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/ConditionalCommandExecution/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/include"
    )
    target_compile_definitions(GPlatformSceneCommandParserTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformSceneCommandParserTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.SceneCommandParser COMMAND GPlatformSceneCommandParserTests)

    target_link_libraries(GPlatformSceneCommandParserTests PRIVATE GPlatformConditionalCommandExecution GPlatformSceneCommandProcessorTestSupport)

    add_executable(GPlatformAdditiveSceneLoadingTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/tests/AdditiveSceneLoadingTests.cpp
    )
    target_compile_definitions(GPlatformAdditiveSceneLoadingTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformAdditiveSceneLoadingTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformAdditiveSceneLoadingTests PRIVATE GPlatformRuntime)
    if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
        target_compile_options(GPlatformAdditiveSceneLoadingTests PRIVATE /fsanitize=address)
        target_link_options(GPlatformAdditiveSceneLoadingTests PRIVATE /fsanitize=address)
    endif()
    add_test(NAME GPlatform.AdditiveSceneLoading COMMAND GPlatformAdditiveSceneLoadingTests)
    set_tests_properties(GPlatform.AdditiveSceneLoading PROPERTIES
        LABELS "scene;additive;async;integration" TIMEOUT 90)

    add_executable(GPlatformAsyncSceneSavePipelineTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/tests/AsyncSceneSavePipelineTests.cpp
    )
    target_compile_definitions(GPlatformAsyncSceneSavePipelineTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformAsyncSceneSavePipelineTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformAsyncSceneSavePipelineTests PRIVATE GPlatformRuntime)
    if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
        target_compile_options(GPlatformAsyncSceneSavePipelineTests PRIVATE /fsanitize=address)
        target_link_options(GPlatformAsyncSceneSavePipelineTests PRIVATE /fsanitize=address)
    endif()
    add_test(NAME GPlatform.AsyncSceneSavePipeline COMMAND GPlatformAsyncSceneSavePipelineTests)
    set_tests_properties(GPlatform.AsyncSceneSavePipeline PROPERTIES
        LABELS "scene;serialization;async;save;integration" TIMEOUT 90)

