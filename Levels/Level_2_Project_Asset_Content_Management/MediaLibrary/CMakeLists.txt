# The Media Library is compiled into the shared runtime, but owns its sources and API here.
target_sources(GPlatformRuntime PRIVATE
    src/MediaLibraryService.cpp
    src/MediaMetadataExtractor.cpp
    src/MediaProcessingService.cpp
)
target_include_directories(GPlatformRuntime PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
