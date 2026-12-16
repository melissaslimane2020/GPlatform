# System 16: asynchronous media processing.
target_sources(GPlatformRuntime PRIVATE
    src/MediaProcessingService.cpp
)
target_include_directories(GPlatformRuntime PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
