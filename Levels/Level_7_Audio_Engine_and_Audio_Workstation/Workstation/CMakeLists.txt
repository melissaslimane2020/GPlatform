# System 90 — Audio Workstation project-bound, non-destructive session model.
include(GNUInstallDirs)

add_library(GPlatformAudioWorkstation STATIC
    src/AudioWorkstationSession.cpp
    src/AudioWorkstationWorkspace.cpp
)
add_library(GPlatform::AudioWorkstation ALIAS GPlatformAudioWorkstation)
target_include_directories(GPlatformAudioWorkstation
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/VoiceManagement/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_features(GPlatformAudioWorkstation PUBLIC cxx_std_20)

if(GPLATFORM_AUDIO_BUILD_TESTS)
    enable_testing()
    add_executable(GPlatformAudioWorkstationSessionTests tests/AudioWorkstationSessionTests.cpp)
    target_link_libraries(GPlatformAudioWorkstationSessionTests PRIVATE GPlatform::AudioWorkstation)
    if(MSVC)
        target_compile_options(GPlatformAudioWorkstationSessionTests PRIVATE /W4 /permissive- /UNDEBUG)
    else()
        target_compile_options(GPlatformAudioWorkstationSessionTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.AudioWorkstationSession COMMAND GPlatformAudioWorkstationSessionTests)
    set_tests_properties(GPlatform.AudioWorkstationSession PROPERTIES LABELS "audio;workstation;session;unit")

    add_executable(GPlatformAudioWorkstationWorkspaceTests tests/AudioWorkstationWorkspaceTests.cpp)
    target_link_libraries(GPlatformAudioWorkstationWorkspaceTests PRIVATE GPlatform::AudioWorkstation)
    if(MSVC)
        target_compile_options(GPlatformAudioWorkstationWorkspaceTests PRIVATE /W4 /permissive- /UNDEBUG)
    else()
        target_compile_options(GPlatformAudioWorkstationWorkspaceTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.AudioWorkstationWorkspace COMMAND GPlatformAudioWorkstationWorkspaceTests)
    set_tests_properties(GPlatform.AudioWorkstationWorkspace PROPERTIES LABELS "audio;workstation;workspace;unit")
endif()

# AudioPreviewController.hpp is a Level 10/runtime integration adapter, not part
# of the standalone Level 7 package: it depends on Level 6's internal
# GPlatform/Runtime/Internal/GameRuntime.hpp contract. Keep it source-visible to
# the editor build but do not publish that internal dependency to installed users.
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/Audio/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform/Audio"
    PATTERN "AudioPreviewController.hpp" EXCLUDE)
