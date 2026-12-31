cmake_minimum_required(VERSION 3.20)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
find_package(Threads REQUIRED)

option(GPLATFORM_DIAGNOSTICS_BUILD_TESTS "Build Foundation diagnostics tests" ${GPLATFORM_BUILD_TESTS})
option(GPLATFORM_DIAGNOSTICS_BUILD_EXAMPLES "Build diagnostics examples" OFF)

# Foundation owns the implementation. Higher-level products consume this stable
# target; domain-specific adapters remain optional integration units.
add_library(GPlatformDiagnostics
    src/Core/DiagnosticsService.cpp
    src/Logging/Logger.cpp
    integrations/CoreLoggerAdapter.cpp
    src/Sinks/Sinks.cpp
    src/Storage/Storage.cpp
    src/Metrics/Metrics.cpp
    src/Crash/CrashReporter.cpp
    src/Health/HealthMonitor.cpp
    src/Export/Exporters.cpp
    src/Platform/PlatformDiagnostics.cpp
    src/Sampling/Sampling.cpp
    src/Aggregation/Aggregation.cpp
    src/Alerts/Alerts.cpp
    integrations/RuntimeDiagnosticsAdapter.cpp
    integrations/SceneDiagnosticsAdapter.cpp
    integrations/RendererDiagnosticsAdapter.cpp
    integrations/EventsDiagnosticsAdapter.cpp
    integrations/MemoryDiagnosticsAdapter.cpp
    integrations/project/ProjectDiagnosticsAdapter.cpp
    integrations/plugins/PluginDiagnosticsAdapter.cpp
)
add_library(GPlatform::Diagnostics ALIAS GPlatformDiagnostics)
set_target_properties(GPlatformDiagnostics PROPERTIES
    EXPORT_NAME Diagnostics
    POSITION_INDEPENDENT_CODE ON
)
target_compile_features(GPlatformDiagnostics PUBLIC cxx_std_20)
target_link_libraries(GPlatformDiagnostics PUBLIC Threads::Threads)
target_include_directories(GPlatformDiagnostics PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Engine/include>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/integrations/include>
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/TracingProfiling/include>"
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
if(TARGET GPlatformLevel1EventBus)
    get_target_property(_gplatform_eventbus_includes GPlatformLevel1EventBus INTERFACE_INCLUDE_DIRECTORIES)
    if(_gplatform_eventbus_includes)
        target_include_directories(GPlatformDiagnostics PRIVATE ${_gplatform_eventbus_includes})
    endif()
endif()
if(WIN32)
    target_link_libraries(GPlatformDiagnostics PRIVATE dbghelp)
    target_compile_definitions(GPlatformDiagnostics PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
endif()
if(BUILD_SHARED_LIBS)
    target_compile_definitions(GPlatformDiagnostics PUBLIC GPLATFORM_DIAGNOSTICS_SHARED PRIVATE GPLATFORM_DIAGNOSTICS_EXPORTS)
endif()
if(MSVC)
    target_compile_options(GPlatformDiagnostics PRIVATE /W4 /permissive- /Zc:__cplusplus)
else()
    target_compile_options(GPlatformDiagnostics PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_library(GPlatformLevel1LoggingDiagnostics INTERFACE)
add_library(GPlatform::Level1::LoggingDiagnostics ALIAS GPlatformLevel1LoggingDiagnostics)
target_link_libraries(GPlatformLevel1LoggingDiagnostics INTERFACE GPlatformDiagnostics)

if(GPLATFORM_DIAGNOSTICS_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
if(GPLATFORM_DIAGNOSTICS_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

configure_package_config_file(
        cmake/GPlatformDiagnosticsConfig.cmake.in
        ${CMAKE_CURRENT_BINARY_DIR}/GPlatformDiagnosticsConfig.cmake
        INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformDiagnostics
    )
    configure_file(cmake/GPlatformDiagnosticsVersion.cmake.in
        ${CMAKE_CURRENT_BINARY_DIR}/GPlatformDiagnosticsVersion.cmake @ONLY)
    install(TARGETS GPlatformDiagnostics EXPORT GPlatformDiagnosticsTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(DIRECTORY include/GPlatform/Diagnostics DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/GPlatform)
    install(FILES
        "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/TracingProfiling/include/GPlatform/Diagnostics/Core/TracingProfilingApi.hpp"
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/GPlatform/Diagnostics/Core
    )
    install(FILES
        "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/TracingProfiling/include/GPlatform/Diagnostics/Export/ChromeTraceExporter.hpp"
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/GPlatform/Diagnostics/Export
    )
    install(DIRECTORY integrations/include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    install(EXPORT GPlatformDiagnosticsTargets FILE GPlatformDiagnosticsTargets.cmake
        NAMESPACE GPlatform:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformDiagnostics)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/GPlatformDiagnosticsConfig.cmake
        ${CMAKE_CURRENT_BINARY_DIR}/GPlatformDiagnosticsVersion.cmake
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformDiagnostics)
