# System 78 owns playback API and implementation sources.
add_library(GPlatformTimelinePlaybackRuntimeObjects OBJECT
    src/TimelinePlaybackRuntime.cpp
    src/TimelinePlaybackScheduler.cpp
)
gplatform_configure_runtime_object(GPlatformTimelinePlaybackRuntimeObjects)
target_include_directories(GPlatformTimelinePlaybackRuntimeObjects PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineClips/include"
)
target_sources(GPlatformRuntime PRIVATE $<TARGET_OBJECTS:GPlatformTimelinePlaybackRuntimeObjects>)
add_library(GPlatformTimelinePlaybackRuntime INTERFACE)
target_include_directories(GPlatformTimelinePlaybackRuntime INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineClips/include"
)
