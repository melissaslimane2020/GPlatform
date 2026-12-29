cmake_minimum_required(VERSION 3.20)
project(GPlatformSubsystems VERSION 1.0.0 LANGUAGES CXX)
find_package(Threads REQUIRED)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

# DependencyGraph is a standalone engine. Its implementation does not live in
# or link against the service lifecycle library.
add_library(GPlatformDependencyGraphCore STATIC
    src/GraphAudit.cpp
    src/GraphEvents.cpp
    src/GraphIngestion.cpp
    src/SnapshotRepository.cpp
    src/IncrementalAnalyzer.cpp
)
add_library(GPlatform::DependencyGraphCore ALIAS GPlatformDependencyGraphCore)
target_compile_features(GPlatformDependencyGraphCore PUBLIC cxx_std_20)
target_link_libraries(GPlatformDependencyGraphCore PUBLIC Threads::Threads)
target_include_directories(GPlatformDependencyGraphCore PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
set_target_properties(GPlatformDependencyGraphCore PROPERTIES
    CXX_EXTENSIONS OFF POSITION_INDEPENDENT_CODE ON EXPORT_NAME DependencyGraphCore
)
if(MSVC)
    target_compile_options(GPlatformDependencyGraphCore PRIVATE /W4 /permissive- /Zc:__cplusplus)
else()
    target_compile_options(GPlatformDependencyGraphCore PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Lifecycle remains an independent library and does not pull in Graph services.
add_library(GPlatformSubsystems STATIC
    src/SubsystemCore.cpp
    src/SubsystemSupport.cpp
    src/SubsystemLifecycle.cpp
)
add_library(GPlatform::Subsystems ALIAS GPlatformSubsystems)
target_compile_features(GPlatformSubsystems PUBLIC cxx_std_20)
target_link_libraries(GPlatformSubsystems PUBLIC Threads::Threads)
target_include_directories(GPlatformSubsystems PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
set_target_properties(GPlatformSubsystems PROPERTIES
    CXX_EXTENSIONS OFF POSITION_INDEPENDENT_CODE ON EXPORT_NAME Subsystems
)
if(MSVC)
    target_compile_options(GPlatformSubsystems PRIVATE /W4 /permissive- /Zc:__cplusplus)
else()
    target_compile_options(GPlatformSubsystems PRIVATE -Wall -Wextra -Wpedantic)
endif()

option(GPLATFORM_SUBSYSTEMS_BUILD_TESTS "Build DependencyGraph and Subsystems tests" ON)
if(GPLATFORM_SUBSYSTEMS_BUILD_TESTS)
    enable_testing()
    add_executable(gplatform_subsystems_tests tests/SubsystemsTests.cpp)
    target_link_libraries(gplatform_subsystems_tests PRIVATE GPlatform::Subsystems Threads::Threads)
    if(MSVC)
        target_compile_options(gplatform_subsystems_tests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(gplatform_subsystems_tests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.Subsystems.Core COMMAND gplatform_subsystems_tests)

    add_executable(gplatform_subsystems_header_isolation_tests tests/SubsystemsHeaderIsolationTests.cpp)
    target_link_libraries(gplatform_subsystems_header_isolation_tests PRIVATE GPlatform::Subsystems)
    target_compile_features(gplatform_subsystems_header_isolation_tests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(gplatform_subsystems_header_isolation_tests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(gplatform_subsystems_header_isolation_tests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.Subsystems.HeaderIsolation COMMAND gplatform_subsystems_header_isolation_tests)

    add_executable(gplatform_dependency_graph_tests tests/DependencyGraphTests.cpp)
    target_link_libraries(gplatform_dependency_graph_tests PRIVATE GPlatformDependencyGraphCore)
    if(MSVC)
        target_compile_options(gplatform_dependency_graph_tests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(gplatform_dependency_graph_tests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.DependencyGraph.AtomicSnapshots COMMAND gplatform_dependency_graph_tests)

    foreach(_case IN ITEMS GraphAnalysis CycleAnalyzer DependencyResolver GraphConstraint SnapshotRepository IncrementalAnalyzer GraphIngestion GraphEvents Provenance GraphFingerprint GraphProperty AnalysisLimits GraphSchema GraphAudit GraphExplorer)
        add_executable(gplatform_dependency_graph_${_case}_tests tests/${_case}Tests.cpp)
        target_link_libraries(gplatform_dependency_graph_${_case}_tests PRIVATE GPlatformDependencyGraphCore)
        if(MSVC)
            target_compile_options(gplatform_dependency_graph_${_case}_tests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
        else()
            target_compile_options(gplatform_dependency_graph_${_case}_tests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
        endif()
        add_test(NAME GPlatform.DependencyGraph.${_case} COMMAND gplatform_dependency_graph_${_case}_tests)
        set_tests_properties(GPlatform.DependencyGraph.${_case} PROPERTIES LABELS "dependency-graph;unit;${_case}" TIMEOUT 60)
    endforeach()

    add_executable(gplatform_version_range_tests tests/VersionRangeTests.cpp)
    target_link_libraries(gplatform_version_range_tests PRIVATE GPlatformDependencyGraphCore)
    if(MSVC)
        target_compile_options(gplatform_version_range_tests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(gplatform_version_range_tests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.DependencyGraph.VersionRanges COMMAND gplatform_version_range_tests)

    add_test(NAME GPlatform.DependencyGraph.InstallConsume
        COMMAND ${CMAKE_COMMAND}
            -DDEPENDENCY_GRAPH_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/..
            -DTEST_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/tests/InstallConsumer
            -DTEST_BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}/install-consume
            -DINSTALL_PREFIX=${CMAKE_CURRENT_BINARY_DIR}/install-consume/prefix
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/InstallConsume.cmake
    )
    set_tests_properties(GPlatform.DependencyGraph.InstallConsume PROPERTIES LABELS "dependency-graph;package;integration" TIMEOUT 180)
    set_tests_properties(GPlatform.DependencyGraph.VersionRanges PROPERTIES LABELS "dependency-graph;unit;versioning" TIMEOUT 30)
    set_tests_properties(GPlatform.DependencyGraph.AtomicSnapshots PROPERTIES LABELS "dependency-graph;unit;atomicity;constraints" TIMEOUT 30)
endif()

option(GPLATFORM_DEPENDENCY_GRAPH_BUILD_BENCHMARKS "Build reproducible DependencyGraph benchmarks" OFF)
if(GPLATFORM_DEPENDENCY_GRAPH_BUILD_BENCHMARKS)
    add_executable(gplatform_dependency_graph_benchmarks benchmarks/DependencyGraphBenchmarks.cpp)
    target_link_libraries(gplatform_dependency_graph_benchmarks PRIVATE GPlatformDependencyGraphCore Threads::Threads)
endif()

option(GPLATFORM_SUBSYSTEMS_BUILD_EXAMPLES "Build DependencyGraph examples" OFF)
if(GPLATFORM_SUBSYSTEMS_BUILD_EXAMPLES)
    add_subdirectory(examples/GenericDependencyGraph)
endif()

configure_package_config_file(
    cmake/GPlatformSubsystemsConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/GPlatformSubsystemsConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformSubsystems
)
write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/GPlatformSubsystemsVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(TARGETS GPlatformDependencyGraphCore EXPORT GPlatformDependencyGraphTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
install(TARGETS GPlatformSubsystems EXPORT GPlatformSubsystemsTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
install(DIRECTORY include/GPlatform/Subsystems/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/GPlatform/Subsystems
)
install(EXPORT GPlatformDependencyGraphTargets
    FILE GPlatformDependencyGraphTargets.cmake
    NAMESPACE GPlatform::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformSubsystems
)
install(EXPORT GPlatformSubsystemsTargets
    FILE GPlatformSubsystemsTargets.cmake
    NAMESPACE GPlatform::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformSubsystems
)
install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/GPlatformSubsystemsConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/GPlatformSubsystemsVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformSubsystems
)
