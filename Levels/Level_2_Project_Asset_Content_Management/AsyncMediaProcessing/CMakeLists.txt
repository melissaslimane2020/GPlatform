# System 16: asynchronous media processing.
add_library(GPlatformAsyncMediaProcessingObjects OBJECT
    src/MediaProcessingService.cpp
    src/MediaArtifactCache.cpp
    src/WindowsMediaProcessingBackend.cpp
)
gplatform_configure_runtime_object(GPlatformAsyncMediaProcessingObjects)
target_include_directories(GPlatformAsyncMediaProcessingObjects PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_sources(GPlatformRuntime PRIVATE $<TARGET_OBJECTS:GPlatformAsyncMediaProcessingObjects>)
target_include_directories(GPlatformRuntime PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)


# The root runtime CMake file owns the single integration-test target to avoid duplicate target registration.
# Windows codec, hashing, COM and Media Foundation dependencies are isolated in the backend.
target_link_libraries(GPlatformRuntime PRIVATE bcrypt windowscodecs ole32 mfplat mfreadwrite mfuuid)
