# Media Metadata Extraction owns its public metadata model and decoder-backed extractor.
target_sources(GPlatformRuntime PRIVATE
    src/MediaMetadataExtractor.cpp
)
target_include_directories(GPlatformRuntime PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
