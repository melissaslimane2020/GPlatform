# Test targets owned by Level_3_3D_World_and_Scenes / DifferentialSceneSnapshots; included only by the repository test configuration.

    add_executable(GPlatformDifferentialSceneSnapshotTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/DifferentialSceneSnapshots/tests/DifferentialSceneSnapshotSystemTests.cpp
    )
    target_include_directories(GPlatformDifferentialSceneSnapshotTests PRIVATE
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/DifferentialSceneSnapshots/include"
        
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldPersistence/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/Hierarchy/include"
    )
    target_compile_definitions(GPlatformDifferentialSceneSnapshotTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformDifferentialSceneSnapshotTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformDifferentialSceneSnapshotTests PRIVATE GPlatformRuntime)
    if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
        target_compile_options(GPlatformDifferentialSceneSnapshotTests PRIVATE /fsanitize=address)
        target_link_options(GPlatformDifferentialSceneSnapshotTests PRIVATE /fsanitize=address)
    endif()
    add_test(NAME GPlatform.DifferentialSceneSnapshots COMMAND GPlatformDifferentialSceneSnapshotTests)
    set_tests_properties(GPlatform.DifferentialSceneSnapshots PROPERTIES
        LABELS "scene;snapshots;differential;integration" TIMEOUT 60)
