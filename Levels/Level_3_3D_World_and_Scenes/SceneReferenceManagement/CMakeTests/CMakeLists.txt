# Test targets owned by Level_3_3D_World_and_Scenes / SceneReferenceManagement; included only by the repository test configuration.

    add_executable(GPlatformSceneReferenceManagementTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneReferenceManagement/tests/SceneReferenceManagementTests.cpp
    )
    target_include_directories(GPlatformSceneReferenceManagementTests PRIVATE
        
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneReferenceManagement/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include"
    )
    target_compile_options(GPlatformSceneReferenceManagementTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformSceneReferenceManagementTests PRIVATE GPlatformRuntime ole32)
    add_test(NAME GPlatform.SceneReferenceManagement COMMAND GPlatformSceneReferenceManagementTests)
endif()


if(GPLATFORM_BUILD_TESTS)
