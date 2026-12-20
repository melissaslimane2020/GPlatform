cmake_minimum_required(VERSION 3.20)
project(GPlatformDependencyGraph VERSION 1.0.0 LANGUAGES CXX)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
add_subdirectory(Subsystems)

# The public graph target depends only on the graph engine, never on the
# service-lifecycle registry/orchestrator.
add_library(GPlatformLevel1DependencyGraph INTERFACE)
add_library(GPlatform::Level1::DependencyGraph ALIAS GPlatformLevel1DependencyGraph)
set_target_properties(GPlatformLevel1DependencyGraph PROPERTIES EXPORT_NAME DependencyGraph)
target_link_libraries(GPlatformLevel1DependencyGraph INTERFACE
    $<BUILD_INTERFACE:GPlatformDependencyGraphCore>
    $<INSTALL_INTERFACE:GPlatform::Level1::DependencyGraphCore>
)

configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/GPlatformDependencyGraphConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/GPlatformDependencyGraphConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformDependencyGraph
)
write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/GPlatformDependencyGraphVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(DIRECTORY Subsystems/include/GPlatform/DependencyGraph/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/GPlatform/DependencyGraph
)
install(TARGETS GPlatformLevel1DependencyGraph EXPORT GPlatformDependencyGraphTargets)
install(EXPORT GPlatformDependencyGraphTargets
    FILE GPlatformDependencyGraphTargets.cmake
    NAMESPACE GPlatform::Level1::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformDependencyGraph
)
install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/GPlatformDependencyGraphConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/GPlatformDependencyGraphVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformDependencyGraph
)
