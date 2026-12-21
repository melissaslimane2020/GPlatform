# Test targets owned by Level_3_3D_World_and_Scenes / SceneInstancing; included only by the repository test configuration.

    add_executable(GPlatformSceneInstancingTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneInstancing/tests/SceneInstancingSystemTests.cpp
    )
    target_include_directories(GPlatformSceneInstancingTests PRIVATE
        
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneInstancing/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/Hierarchy/include"
    )
    target_compile_options(GPlatformSceneInstancingTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformSceneInstancingTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.SceneInstancing COMMAND GPlatformSceneInstancingTests)
    set_tests_properties(GPlatform.SceneInstancing PROPERTIES LABELS "scene;instancing;integration" TIMEOUT 60)
