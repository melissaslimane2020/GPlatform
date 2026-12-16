# Game Packaging & Cooker is the single owner of project distribution,
# package cooking/extraction, dependency-aware export, and package integrity.
if(NOT TARGET GPlatformRuntime)
    message(FATAL_ERROR "GamePackagingAndCooker must be added after GPlatformRuntime is defined.")
endif()

target_sources(GPlatformRuntime PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/AssetCooker.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ProjectExportService.cpp"
)
target_include_directories(GPlatformRuntime PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
)

# Standalone command-line cooker for portable .gpack project packages.
add_executable(GPlatformCooker tools/CookerMain.cpp)
target_include_directories(GPlatformCooker PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/include"
)
target_compile_definitions(GPlatformCooker PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformCooker PRIVATE GPlatformRuntime ole32 windowscodecs)
if(MSVC)
    set_property(TARGET GPlatformCooker PROPERTY MSVC_RUNTIME_LIBRARY "${GPLATFORM_MSVC_RUNTIME_LIBRARY}")
    target_compile_options(GPlatformCooker PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformCooker PRIVATE /WX)
    endif()
endif()

install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform"
)
