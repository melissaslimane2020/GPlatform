# Test targets owned by Level_2_Project_Asset_Content_Management / AsyncMediaProcessing; included only by the repository test configuration.

    add_executable(GPlatformMediaProcessingTests ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AsyncMediaProcessing/tests/MediaProcessingTests.cpp)
    target_compile_definitions(GPlatformMediaProcessingTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformMediaProcessingTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformMediaProcessingTests PRIVATE GPlatformRuntime windowscodecs ole32)
    add_test(NAME GPlatform.AsyncMediaProcessing COMMAND GPlatformMediaProcessingTests)
    set_tests_properties(GPlatform.AsyncMediaProcessing PROPERTIES
        LABELS "media;processing;integration;stress;security;concurrency;persistence"
        TIMEOUT 90
    )


    # SceneCommandProcessor is compiled once and shared by its two integration tests.
