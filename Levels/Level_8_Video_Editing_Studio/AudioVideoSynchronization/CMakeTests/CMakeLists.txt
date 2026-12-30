# Test targets owned by Level_8_Video_Editing_Studio / AudioVideoSynchronization; included only by the repository test configuration.

    add_executable(GPlatformAudioVideoSynchronizationTests ${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/AudioVideoSynchronization/tests/AudioVideoSynchronizationTests.cpp)
    target_include_directories(GPlatformAudioVideoSynchronizationTests PRIVATE
        "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/KeyframesAndTemporalAutomation/include"
    )
    target_link_libraries(GPlatformAudioVideoSynchronizationTests PRIVATE GPlatformAudioVideoSynchronization)
    target_compile_options(GPlatformAudioVideoSynchronizationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.AudioVideoSynchronization COMMAND GPlatformAudioVideoSynchronizationTests)
