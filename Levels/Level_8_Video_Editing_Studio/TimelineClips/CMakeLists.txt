# TimelineClips owns timeline serialization and visual-effect evaluation.
add_library(GPlatformTimelineClipsObjects OBJECT
    src/Timeline/TimelineVisualEffectsEngine.cpp
    src/Timeline/TimelineSerializer.cpp
)
gplatform_configure_runtime_object(GPlatformTimelineClipsObjects)
target_include_directories(GPlatformTimelineClipsObjects PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_sources(GPlatformRuntime PRIVATE $<TARGET_OBJECTS:GPlatformTimelineClipsObjects>)


# Timeline serialization and effect contracts are consumed by the installed playback runtime.
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
