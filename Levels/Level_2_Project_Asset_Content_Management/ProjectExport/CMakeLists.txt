# Project Export is a focused Level 2 module whose implementation is linked into the
# editor-independent runtime. Its dependencies (Project Management, Asset Registry,
# Asset Cooking, Dependency Extraction, Scene, and Timeline) are supplied by Runtime.
if(NOT TARGET GPlatformRuntime)
    message(FATAL_ERROR "ProjectExport must be added after GPlatformRuntime is defined.")
endif()

target_sources(GPlatformRuntime PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ProjectExportService.cpp"
)
target_include_directories(GPlatformRuntime PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
)
