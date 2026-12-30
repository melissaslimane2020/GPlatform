if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformWorldTransitionTests
        tests/WorldTransitionSystemTests.cpp
    )
    target_include_directories(GPlatformWorldTransitionTests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/AsyncSceneLoading/include"
    )
    target_compile_definitions(GPlatformWorldTransitionTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformWorldTransitionTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformWorldTransitionTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.WorldTransitions COMMAND GPlatformWorldTransitionTests)
    set_tests_properties(GPlatform.WorldTransitions PROPERTIES
        LABELS "world;scene;transition;integration" TIMEOUT 60)

    add_executable(GPlatformSceneTransitionFrameworkTests
        tests/SceneTransitionFrameworkTests.cpp
    )
    target_include_directories(GPlatformSceneTransitionFrameworkTests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/AsyncSceneLoading/include"
    )
    target_compile_definitions(GPlatformSceneTransitionFrameworkTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformSceneTransitionFrameworkTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformSceneTransitionFrameworkTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.SceneTransitionFramework COMMAND GPlatformSceneTransitionFrameworkTests)
    set_tests_properties(GPlatform.SceneTransitionFramework PROPERTIES
        LABELS "scene;world;transition;integration" TIMEOUT 60)
endif()
