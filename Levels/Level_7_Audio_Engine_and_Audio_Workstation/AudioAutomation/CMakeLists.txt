# System 62 — Audio Automation. This module owns its public API and tests.
include(GNUInstallDirs)

add_library(GPlatformAudioAutomation INTERFACE)
add_library(GPlatform::AudioAutomation ALIAS GPlatformAudioAutomation)

target_include_directories(GPlatformAudioAutomation
    INTERFACE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/VoiceManagement/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_features(GPlatformAudioAutomation INTERFACE cxx_std_20)

if(GPLATFORM_AUDIO_BUILD_TESTS)
    add_executable(GPlatformAudioAutomationTests tests/AudioAutomationTests.cpp)
    target_link_libraries(GPlatformAudioAutomationTests PRIVATE GPlatformAudioAutomation)
    if(MSVC)
        target_compile_options(GPlatformAudioAutomationTests PRIVATE /W4 /permissive- /UNDEBUG)
    else()
        target_compile_options(GPlatformAudioAutomationTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.AudioAutomation COMMAND GPlatformAudioAutomationTests)
    set_tests_properties(GPlatform.AudioAutomation PROPERTIES LABELS "audio;automation;unit")
endif()

install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/Audio/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform/Audio"
)
