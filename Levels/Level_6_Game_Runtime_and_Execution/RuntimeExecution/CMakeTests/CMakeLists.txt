# Test targets owned by Level_6_Game_Runtime_and_Execution / RuntimeExecution; included only by the repository test configuration.

    add_executable(GPlatformRuntimeSystemsTests ${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/tests/RuntimeSystemsTests.cpp)
    target_compile_definitions(GPlatformRuntimeSystemsTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformRuntimeSystemsTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    target_link_libraries(GPlatformRuntimeSystemsTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.RuntimeSystems COMMAND GPlatformRuntimeSystemsTests)

    add_executable(GPlatformFrameExecutionPipelineTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/tests/FrameExecutionPipelineTests.cpp
    )
    target_compile_definitions(GPlatformFrameExecutionPipelineTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformFrameExecutionPipelineTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformFrameExecutionPipelineTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.FrameExecutionPipeline COMMAND GPlatformFrameExecutionPipelineTests)

    add_executable(GPlatformRuntimeApiTests ${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/tests/RuntimeApiTests.cpp)
    target_compile_definitions(GPlatformRuntimeApiTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformRuntimeApiTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    target_link_libraries(GPlatformRuntimeApiTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.RuntimeApi COMMAND GPlatformRuntimeApiTests)

    add_executable(GPlatformEditorRuntimeCompatibilityTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/tests/EditorRuntimeCompatibilityTests.cpp
    )
    target_compile_definitions(GPlatformEditorRuntimeCompatibilityTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformEditorRuntimeCompatibilityTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformEditorRuntimeCompatibilityTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.EditorRuntimeCompatibility COMMAND GPlatformEditorRuntimeCompatibilityTests)
