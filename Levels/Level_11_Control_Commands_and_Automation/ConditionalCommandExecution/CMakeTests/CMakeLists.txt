# Test targets owned by Level_11_Control_Commands_and_Automation / ConditionalCommandExecution; included only by the repository test configuration.

    add_executable(GPlatformConditionalCommandExecutionTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/ConditionalCommandExecution/tests/ConditionalCommandExecutionTests.cpp
    )
    target_include_directories(GPlatformConditionalCommandExecutionTests PRIVATE
        
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/ConditionalCommandExecution/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/CommandDependencyGraph/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/CommandPermissionSystem/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/EntityTargetResolution/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/TransactionalCommandExecution/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/include"
    )
    target_compile_definitions(GPlatformConditionalCommandExecutionTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformConditionalCommandExecutionTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformConditionalCommandExecutionTests PRIVATE GPlatformConditionalCommandExecution GPlatformSceneCommandProcessorTestSupport)
    add_test(NAME GPlatform.ConditionalCommandExecution COMMAND GPlatformConditionalCommandExecutionTests)

endif()

if(GPLATFORM_SANITIZER STREQUAL "ADDRESS" AND GPLATFORM_BUILD_TESTS)
    foreach(target IN ITEMS GPlatformCoreTests GPlatformRuntimeSystemsTests GPlatformRuntimePluginTests GPlatformTestRuntimePlugin GPlatformAudioTests GPlatformAudioSceneTests GPlatformRuntimeAudioSourceTests GPlatformScenePickingTests GPlatformEditorEditIsolationTests GPlatformApplicationCompositionRootTests GPlatformEditTransactionTests GPlatformRuntimeApiTests GPlatformContentBrowserTests GPlatformProjectPersistenceTests GPlatformAssetRegistrySecurityTests GPlatformMediaProcessingTests GPlatformTimelineEngineTests GPlatformPlaybackControllerTests GPlatformMediaFoundationDecoderTests GPlatformAudioVideoSynchronizationTests GPlatformTimelinePlaybackIntegrationTests GPlatformTimelineExportIntegrationTests GPlatformTimelineOfflineRendererTests GPlatformTimelineColorCorrectionTests GPlatformTimelineColorGradingTests GPlatformThemeTests GPlatformThemeDesignerTests GPlatformThemePreviewTests GPlatformThemeProfilesRepositoryTests GPlatformThemeLayoutTests GPlatformThemeTokenTests GPlatformWidgetStylingEngineTests GPlatformWin32WidgetStylingAdapterTests GPlatformSceneCommandParserTests GPlatformConditionalCommandExecutionTests GPlatformEntityTargetResolutionTests GPlatformTransactionalCommandExecutionTests)
        if(TARGET ${target})
            target_compile_options(${target} PRIVATE /fsanitize=address)
            target_link_options(${target} PRIVATE /fsanitize=address)
        endif()
    endforeach()
endif()

if(GPLATFORM_BUILD_TESTS)
