# Test targets owned by Level_3_3D_World_and_Scenes / WorldStreaming; included only by the repository test configuration.

    add_executable(GPlatformWorldStreamingTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldStreaming/tests/WorldStreamingSystemTests.cpp
    )
    target_compile_definitions(GPlatformWorldStreamingTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformWorldStreamingTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformWorldStreamingTests PRIVATE GPlatformRuntime GPlatformWorldStreaming)
    if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
        target_compile_options(GPlatformWorldStreamingTests PRIVATE /fsanitize=address)
        target_link_options(GPlatformWorldStreamingTests PRIVATE /fsanitize=address)
    endif()
    add_test(NAME GPlatform.WorldStreaming COMMAND GPlatformWorldStreamingTests)
    set_tests_properties(GPlatform.WorldStreaming PROPERTIES LABELS "world;streaming;integration" TIMEOUT 60)
endif()

if(GPLATFORM_BUILD_TESTS)
