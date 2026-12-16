# System 89 Content Browser is compiled into the shared runtime and owns its API and sources here.
target_sources(GPlatformRuntime PRIVATE
    src/MediaLibraryService.cpp
)
target_include_directories(GPlatformRuntime PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)