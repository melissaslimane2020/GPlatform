add_library(GPlatformAudioVideoSynchronization INTERFACE)
add_library(GPlatform::AudioVideoSynchronization ALIAS GPlatformAudioVideoSynchronization)

target_include_directories(GPlatformAudioVideoSynchronization INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/VoiceManagement/include>
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/include>
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineClips/include>
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelinePlaybackRuntime/include>
)

target_link_libraries(GPlatformAudioVideoSynchronization INTERFACE GPlatformAudio)
