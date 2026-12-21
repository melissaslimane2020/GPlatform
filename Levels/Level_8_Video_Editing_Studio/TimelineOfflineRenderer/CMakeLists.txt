# TimelineOfflineRenderer owns offline timeline frame rendering.
add_library(GPlatformTimelineOfflineRendererObjects OBJECT src/Timeline/TimelineOfflineRenderer.cpp)
gplatform_configure_runtime_object(GPlatformTimelineOfflineRendererObjects)
target_include_directories(GPlatformTimelineOfflineRendererObjects PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineClips/include"
)
target_sources(GPlatformRuntime PRIVATE $<TARGET_OBJECTS:GPlatformTimelineOfflineRendererObjects>)
