# Test targets owned by Level_8_Video_Editing_Studio / VideoComposition; included only by the repository test configuration.

    add_executable(GPlatformTimelineVideoCompositionTests ${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/VideoComposition/tests/TimelineVideoCompositionTests.cpp)
    target_compile_definitions(GPlatformTimelineVideoCompositionTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformTimelineVideoCompositionTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformTimelineVideoCompositionTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.TimelineVideoComposition COMMAND GPlatformTimelineVideoCompositionTests)
