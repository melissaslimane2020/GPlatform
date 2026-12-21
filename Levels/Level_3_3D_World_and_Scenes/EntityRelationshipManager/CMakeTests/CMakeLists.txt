# Test targets owned by Level_3_3D_World_and_Scenes / EntityRelationshipManager; included only by the repository test configuration.

    add_executable(GPlatformEntityRelationshipTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/EntityRelationshipManager/tests/EntityRelationshipManagerTests.cpp
    )
    target_include_directories(GPlatformEntityRelationshipTests PRIVATE
        
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/EntityRelationshipManager/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include"
    )
    target_compile_options(GPlatformEntityRelationshipTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformEntityRelationshipTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.EntityRelationships COMMAND GPlatformEntityRelationshipTests)
