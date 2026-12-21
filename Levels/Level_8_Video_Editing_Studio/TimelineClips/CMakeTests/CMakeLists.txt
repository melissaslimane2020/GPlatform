# Test targets owned by Level_8_Video_Editing_Studio / TimelineClips; included only by the repository test configuration.

    add_executable(GPlatformTimelineEngineTests ${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineClips/tests/TimelineEngineTests.cpp)
    target_compile_definitions(GPlatformTimelineEngineTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformTimelineEngineTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformTimelineEngineTests PRIVATE GPlatformRuntime ole32)
    add_test(NAME GPlatform.TimelineEngine COMMAND GPlatformTimelineEngineTests)

    add_executable(GPlatformTimelineExportIntegrationTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineClips/tests/TimelineExportIntegrationTests.cpp
    )
    target_compile_definitions(GPlatformTimelineExportIntegrationTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformTimelineExportIntegrationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformTimelineExportIntegrationTests PRIVATE GPlatformRuntime ole32 mfplat mfreadwrite mfuuid)
    add_test(NAME GPlatform.TimelineExportIntegration COMMAND GPlatformTimelineExportIntegrationTests)
    set_tests_properties(GPlatform.TimelineExportIntegration PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
