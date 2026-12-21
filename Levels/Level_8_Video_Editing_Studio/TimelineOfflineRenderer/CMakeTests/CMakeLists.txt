# Test targets owned by Level_8_Video_Editing_Studio / TimelineOfflineRenderer; included only by the repository test configuration.

    add_executable(GPlatformTimelineOfflineRendererTests ${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineOfflineRenderer/tests/TimelineOfflineRendererTests.cpp)
    target_include_directories(GPlatformTimelineOfflineRendererTests PRIVATE  "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineOfflineRenderer/include" "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineClips/include")
    target_compile_definitions(GPlatformTimelineOfflineRendererTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformTimelineOfflineRendererTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformTimelineOfflineRendererTests PRIVATE GPlatformRuntime ole32 mfplat mfreadwrite mfuuid)
    add_test(NAME GPlatform.TimelineOfflineRenderer COMMAND GPlatformTimelineOfflineRendererTests)
