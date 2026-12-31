# Test targets owned by Level_6_Game_Runtime_and_Execution / RuntimeDiagnostics; included only by the repository test configuration.

    add_executable(GPlatformAsyncLoggerTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/LoggingDiagnostics/tests/Engine/AsyncLoggerTests.cpp
    )
    target_compile_definitions(GPlatformAsyncLoggerTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformAsyncLoggerTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformAsyncLoggerTests PRIVATE GPlatformDiagnostics)
    add_test(NAME GPlatform.AsyncLogger COMMAND GPlatformAsyncLoggerTests)
    set_tests_properties(GPlatform.AsyncLogger PROPERTIES TIMEOUT 60)

    add_executable(GPlatformRuntimeDiagnosticsTests ${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/LoggingDiagnostics/tests/Runtime/RuntimeDiagnosticsTests.cpp)
    target_compile_definitions(GPlatformRuntimeDiagnosticsTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformRuntimeDiagnosticsTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformRuntimeDiagnosticsTests PRIVATE GPlatformDiagnostics GPlatformRuntime)
    target_include_directories(GPlatformRuntimeDiagnosticsTests BEFORE PRIVATE
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/TracingProfiling/include>"
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SystemScheduler/include>"
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include>"
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/EventBus/include>"
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include>"
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/CoreEngineRuntime/include>"
    )
    target_include_directories(GPlatformRuntimeDiagnosticsTests PRIVATE
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include>"
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/JobSystem/Public>"
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/TracingProfiling/include>"
    )
    add_test(NAME GPlatform.RuntimeDiagnostics COMMAND GPlatformRuntimeDiagnosticsTests)
