# Test targets owned by Level_3_3D_World_and_Scenes / WorldStateSynchronization; included only by the repository test configuration.

    add_executable(GPlatformWorldStateSynchronizationTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldStateSynchronization/tests/WorldStateSynchronizationTests.cpp
    )
    target_compile_definitions(GPlatformWorldStateSynchronizationTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformWorldStateSynchronizationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformWorldStateSynchronizationTests PRIVATE GPlatformRuntime GPlatformWorldStateSynchronization)
    if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
        target_compile_options(GPlatformWorldStateSynchronizationTests PRIVATE /fsanitize=address)
        target_link_options(GPlatformWorldStateSynchronizationTests PRIVATE /fsanitize=address)
    endif()
    add_test(NAME GPlatform.WorldStateSynchronization COMMAND GPlatformWorldStateSynchronizationTests)
    set_tests_properties(GPlatform.WorldStateSynchronization PROPERTIES LABELS "world;synchronization;concurrency" TIMEOUT 60)
endif()

if(GPLATFORM_BUILD_TESTS)
