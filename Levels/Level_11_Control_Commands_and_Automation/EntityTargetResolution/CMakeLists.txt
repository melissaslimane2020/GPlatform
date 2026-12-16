# System 100 — Entity Target Resolution
if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformEntityTargetResolutionTests
        tests/EntityTargetResolutionTests.cpp
        "${PROJECT_SOURCE_DIR}/src/Scene/SceneCommandProcessor.cpp"
    )
    target_include_directories(GPlatformEntityTargetResolutionTests PRIVATE
        "${PROJECT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/EntityTargetResolution/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/include"
    )
    target_compile_definitions(GPlatformEntityTargetResolutionTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformEntityTargetResolutionTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformEntityTargetResolutionTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.EntityTargetResolution COMMAND GPlatformEntityTargetResolutionTests)
endif()
