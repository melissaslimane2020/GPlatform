# System 99 — Command Parser
if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformSceneCommandParserTests
        tests/SceneCommandParserTests.cpp
        src/SceneCommandProcessor.cpp
    )
    target_include_directories(GPlatformSceneCommandParserTests PRIVATE
        "${PROJECT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/CommandParser/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/include"
    )
    target_compile_definitions(GPlatformSceneCommandParserTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformSceneCommandParserTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformSceneCommandParserTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.SceneCommandParser COMMAND GPlatformSceneCommandParserTests)
endif()
