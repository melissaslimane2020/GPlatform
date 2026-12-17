# System 16: asynchronous media processing.
target_sources(GPlatformRuntime PRIVATE
    src/MediaProcessingService.cpp
    src/MediaArtifactCache.cpp
    src/WindowsMediaProcessingBackend.cpp
)
target_include_directories(GPlatformRuntime PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)


# The regression test is linked to the real runtime implementation and is discoverable by CTest.
if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformMediaProcessingTests
        tests/MediaProcessingTests.cpp
    )
    target_link_libraries(GPlatformMediaProcessingTests PRIVATE GPlatformRuntime windowscodecs ole32)
    target_compile_options(GPlatformMediaProcessingTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.AsyncMediaProcessing COMMAND GPlatformMediaProcessingTests)
    set_tests_properties(GPlatform.AsyncMediaProcessing PROPERTIES
        LABELS "media;processing;integration"
        TIMEOUT 30
    )
endif()

# Windows codec, hashing, COM and Media Foundation dependencies are isolated in the backend.
target_link_libraries(GPlatformRuntime PRIVATE bcrypt windowscodecs ole32 mfplat mfreadwrite mfuuid)
