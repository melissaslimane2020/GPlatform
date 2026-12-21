# Test targets owned by Level_8_Video_Editing_Studio / ColorGrading; included only by the repository test configuration.

    add_executable(GPlatformTimelineColorGradingTests ${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/ColorGrading/tests/TimelineColorGradingTests.cpp)
    target_compile_definitions(GPlatformTimelineColorGradingTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformTimelineColorGradingTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformTimelineColorGradingTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.TimelineColorGrading COMMAND GPlatformTimelineColorGradingTests)
