# Test targets owned by Level_8_Video_Editing_Studio / ColorCorrection; included only by the repository test configuration.

    add_executable(GPlatformTimelineColorCorrectionTests ${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/ColorCorrection/tests/TimelineColorCorrectionTests.cpp)
    target_compile_definitions(GPlatformTimelineColorCorrectionTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformTimelineColorCorrectionTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformTimelineColorCorrectionTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.TimelineColorCorrection COMMAND GPlatformTimelineColorCorrectionTests)
