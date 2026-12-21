# Test targets owned by Level_3_3D_World_and_Scenes / WorldPersistence; included only by the repository test configuration.

    add_executable(GPlatformSceneSchemaMigrationTests ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldPersistence/tests/SceneSchemaMigrationTests.cpp)
    target_include_directories(GPlatformSceneSchemaMigrationTests PRIVATE
        
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldPersistence/include"
    )
    target_compile_options(GPlatformSceneSchemaMigrationTests PRIVATE /W4 /permissive- /Zc:cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.SceneSchemaMigration COMMAND GPlatformSceneSchemaMigrationTests)

    add_executable(GPlatformWorldPersistenceTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldPersistence/tests/WorldPersistenceSystemTests.cpp
    )
    target_compile_definitions(GPlatformWorldPersistenceTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformWorldPersistenceTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformWorldPersistenceTests PRIVATE GPlatformRuntime)
    if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
        target_compile_options(GPlatformWorldPersistenceTests PRIVATE /fsanitize=address)
        target_link_options(GPlatformWorldPersistenceTests PRIVATE /fsanitize=address)
    endif()
    add_test(NAME GPlatform.WorldPersistence COMMAND GPlatformWorldPersistenceTests)
    set_tests_properties(GPlatform.WorldPersistence PROPERTIES LABELS "world;persistence;integration" TIMEOUT 60)
endif()


if(GPLATFORM_BUILD_TESTS)
