# Test targets owned by Level_3_3D_World_and_Scenes / SceneRecovery; included only by the repository test configuration.

    add_executable(GPlatformSceneRecoveryTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneRecovery/tests/SceneRecoverySystemTests.cpp
    )
    target_include_directories(GPlatformSceneRecoveryTests PRIVATE
        
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneRecovery/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/EventBus/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldPersistence/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/Hierarchy/include"
    )
    target_compile_definitions(GPlatformSceneRecoveryTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformSceneRecoveryTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformSceneRecoveryTests PRIVATE GPlatformRuntime)
    if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
        target_compile_options(GPlatformSceneRecoveryTests PRIVATE /fsanitize=address)
        target_link_options(GPlatformSceneRecoveryTests PRIVATE /fsanitize=address)
    endif()
    add_test(NAME GPlatform.SceneRecovery COMMAND GPlatformSceneRecoveryTests)
    set_tests_properties(GPlatform.SceneRecovery PROPERTIES LABELS "scene;recovery;backup;validation;integration" TIMEOUT 60)
