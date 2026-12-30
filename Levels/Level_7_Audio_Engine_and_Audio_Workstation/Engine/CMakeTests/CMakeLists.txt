# Test targets owned by Level_7_Audio_Engine_and_Audio_Workstation / Engine; included only by the repository test configuration.

    add_executable(GPlatformAudioTests ${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/tests/Integration/AudioTests.cpp)
    target_compile_definitions(GPlatformAudioTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformAudioTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformAudioTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.Audio COMMAND GPlatformAudioTests)

    add_executable(GPlatformAudioSceneTests ${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/tests/Integration/AudioSceneTests.cpp)
    target_compile_definitions(GPlatformAudioSceneTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformAudioSceneTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformAudioSceneTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.AudioScene COMMAND GPlatformAudioSceneTests)

    add_executable(GPlatformRuntimeAudioSourceTests ${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/tests/Integration/RuntimeAudioSourceTests.cpp)
    target_include_directories(GPlatformRuntimeAudioSourceTests PRIVATE
        "${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Workstation/include")
    target_compile_definitions(GPlatformRuntimeAudioSourceTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformRuntimeAudioSourceTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformRuntimeAudioSourceTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.RuntimeAudioSources COMMAND GPlatformRuntimeAudioSourceTests)
