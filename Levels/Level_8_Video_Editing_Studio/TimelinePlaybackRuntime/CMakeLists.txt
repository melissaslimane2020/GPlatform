# System 78 owns playback API and implementation sources.
add_library(GPlatformTimelinePlaybackRuntimeObjects OBJECT
    src/TimelinePlaybackRuntime.cpp
    src/TimelinePlaybackScheduler.cpp
)
gplatform_configure_runtime_object(GPlatformTimelinePlaybackRuntimeObjects)
target_include_directories(GPlatformTimelinePlaybackRuntimeObjects PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineClips/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_4_3D_Content_Creation_and_Editing/MeshSerialization/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_4_3D_Content_Creation_and_Editing/GeometryUndoRedo/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/ModelRendering/include"
)
target_link_libraries(GPlatformTimelinePlaybackRuntimeObjects PRIVATE
    GPlatformMediaFoundationDecoder
    GPlatformVideoComposition
)
target_sources(GPlatformRuntime PRIVATE $<TARGET_OBJECTS:GPlatformTimelinePlaybackRuntimeObjects>)
add_library(GPlatformTimelinePlaybackRuntime INTERFACE)
add_library(GPlatform::TimelinePlaybackRuntime ALIAS GPlatformTimelinePlaybackRuntime)
set_target_properties(GPlatformTimelinePlaybackRuntime PROPERTIES EXPORT_NAME TimelinePlaybackRuntime)
target_include_directories(GPlatformTimelinePlaybackRuntime INTERFACE
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineClips/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
)
target_link_libraries(GPlatformTimelinePlaybackRuntime INTERFACE
    GPlatformMediaFoundationDecoder
    GPlatformVideoComposition
)
install(TARGETS GPlatformTimelinePlaybackRuntime EXPORT GPlatformRuntimeTargets)
