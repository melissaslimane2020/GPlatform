# System 78: Timeline Playback Runtime.
# The runtime implementation is compiled by GPlatformRuntime / the editor target;
# this module owns the public playback API include roots and dependency boundary.
add_library(GPlatformTimelinePlaybackRuntime INTERFACE)
target_include_directories(GPlatformTimelinePlaybackRuntime INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineClips/include"
    "${PROJECT_SOURCE_DIR}/include"
)
