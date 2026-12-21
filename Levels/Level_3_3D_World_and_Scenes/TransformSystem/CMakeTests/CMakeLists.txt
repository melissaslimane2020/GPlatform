# Test targets owned by Level_3_3D_World_and_Scenes / TransformSystem; included only by the repository test configuration.

    add_executable(GPlatformTransformSystemTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/src/TransformSystem.cpp
        ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/tests/TransformSystemTests.cpp
    )
    target_include_directories(GPlatformTransformSystemTests PRIVATE
        
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include"
    )
    target_compile_options(GPlatformTransformSystemTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformTransformSystemTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.TransformSystem COMMAND GPlatformTransformSystemTests)
