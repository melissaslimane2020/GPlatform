cmake_minimum_required(VERSION 3.20)
project(Engine VERSION 0.2.0 LANGUAGES CXX)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
option(ENGINE_BUILD_TESTS "Build engine tests" ON)
option(ENGINE_BUILD_EXAMPLES "Build engine examples" ON)
find_package(Threads REQUIRED)
add_library(Engine STATIC
 src/Core/Error.cpp
 src/Memory/LinearArena.cpp src/Memory/Allocator.cpp src/Memory/MemoryManager.cpp
 src/Threading/ThreadPool.cpp
 src/Events/EventBus.cpp src/Events/AsyncEventQueue.cpp
 src/Tasks/TaskGraph.cpp
 src/Runtime/Engine.cpp
 src/Platform/NativeFileSystem.cpp src/Platform/PlatformInfo.cpp
 src/Time/Clock.cpp
 src/Diagnostics/Logger.cpp src/Diagnostics/Profiler.cpp src/Diagnostics/Metrics.cpp src/Diagnostics/Trace.cpp src/Diagnostics/CrashReporter.cpp
 src/Configuration/ConfigStore.cpp src/Configuration/LayeredConfig.cpp src/Configuration/ConfigWatcher.cpp
 src/Serialization/BinaryArchive.cpp src/Serialization/SchemaRegistry.cpp
 src/Plugins/PluginRegistry.cpp src/Plugins/DynamicLibrary.cpp src/Plugins/PluginManager.cpp)
add_library(Engine::Engine ALIAS Engine)
target_compile_features(Engine PUBLIC cxx_std_20)
target_include_directories(Engine PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include> $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(Engine PUBLIC Threads::Threads PRIVATE ${CMAKE_DL_LIBS})
if(MSVC)
 target_compile_options(Engine PRIVATE /W4 /permissive-)
else()
 target_compile_options(Engine PRIVATE -Wall -Wextra -Wpedantic)
endif()
set_target_properties(Engine PROPERTIES CXX_EXTENSIONS OFF POSITION_INDEPENDENT_CODE ON)
if(ENGINE_BUILD_TESTS)
 enable_testing()
 add_executable(engine_tests tests/Unit/EngineTests.cpp)
 target_link_libraries(engine_tests PRIVATE Engine::Engine)
 add_test(NAME engine_unit COMMAND engine_tests)
 add_executable(engine_integration_tests tests/Integration/RuntimeIntegrationTests.cpp)
 target_link_libraries(engine_integration_tests PRIVATE Engine::Engine)
 add_test(NAME engine_integration COMMAND engine_integration_tests)
 add_executable(engine_concurrency_tests tests/Concurrency/ConcurrencyTests.cpp)
 target_link_libraries(engine_concurrency_tests PRIVATE Engine::Engine)
 add_test(NAME engine_concurrency COMMAND engine_concurrency_tests)
 add_executable(engine_stress_tests tests/Stress/StressTests.cpp)
 target_link_libraries(engine_stress_tests PRIVATE Engine::Engine)
 add_test(NAME engine_stress COMMAND engine_stress_tests)
 add_executable(engine_recovery_tests tests/FailureRecovery/FailureRecoveryTests.cpp)
 target_link_libraries(engine_recovery_tests PRIVATE Engine::Engine)
 add_test(NAME engine_failure_recovery COMMAND engine_recovery_tests)
 add_library(engine_test_plugin MODULE tests/Plugins/TestPlugin.cpp)
 target_compile_features(engine_test_plugin PRIVATE cxx_std_20)
 target_include_directories(engine_test_plugin PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
 add_executable(engine_plugin_tests tests/Plugins/PluginManagerTests.cpp)
 target_link_libraries(engine_plugin_tests PRIVATE Engine::Engine)
 add_test(NAME engine_dynamic_plugin COMMAND engine_plugin_tests $<TARGET_FILE:engine_test_plugin>)
endif()
if(ENGINE_BUILD_EXAMPLES)
 add_executable(engine_minimal examples/minimal/main.cpp)
 target_link_libraries(engine_minimal PRIVATE Engine::Engine)
endif()
install(TARGETS Engine EXPORT EngineTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT EngineTargets FILE EngineTargets.cmake NAMESPACE Engine:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Engine)
configure_package_config_file(cmake/EngineConfig.cmake.in ${CMAKE_CURRENT_BINARY_DIR}/EngineConfig.cmake INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Engine)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/EngineConfigVersion.cmake VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/EngineConfig.cmake ${CMAKE_CURRENT_BINARY_DIR}/EngineConfigVersion.cmake DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Engine)
