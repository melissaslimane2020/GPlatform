# CoreEngineRuntime is the single owner of the Engine Runtime lifecycle implementation.
find_package(Threads REQUIRED)

add_library(GPlatformCoreEngineRuntime STATIC
    Core/Engine.cpp
    Snapshots/EngineSnapshot.cpp
    Observability/RuntimeObservability.cpp
)
add_library(GPlatform::CoreEngineRuntime ALIAS GPlatformCoreEngineRuntime)
set_target_properties(GPlatformCoreEngineRuntime PROPERTIES EXPORT_NAME CoreEngineRuntime)
target_compile_features(GPlatformCoreEngineRuntime PUBLIC cxx_std_20)
target_include_directories(GPlatformCoreEngineRuntime
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Public>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Engine/include>
        $<INSTALL_INTERFACE:include>
)
target_link_libraries(GPlatformCoreEngineRuntime PUBLIC EngineMemory::EngineMemory Threads::Threads)
if(MSVC)
    target_compile_options(GPlatformCoreEngineRuntime PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
else()
    target_compile_options(GPlatformCoreEngineRuntime PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_library(GPlatformLevel1CoreEngineRuntime INTERFACE)
add_library(GPlatform::Level1::CoreEngineRuntime ALIAS GPlatformLevel1CoreEngineRuntime)
target_link_libraries(GPlatformLevel1CoreEngineRuntime INTERFACE GPlatformCoreEngineRuntime)

install(TARGETS GPlatformCoreEngineRuntime EXPORT GPlatformRuntimeTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
install(DIRECTORY Public/Engine/Runtime/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/Engine/Runtime
)

# Runtime tests are colocated with the implementation. A host can enable them
# when the separate Engine support library is available.
if(ENGINE_BUILD_TESTS AND TARGET Engine::Engine)
    foreach(test_case IN ITEMS DeterministicRuntimeTests EngineSnapshotTests FaultIsolationTests LifecycleOrchestrationTests RuntimeObservabilityTests)
        string(REGEX REPLACE "Tests$" "" test_name "${test_case}")
        string(TOLOWER "${test_name}" test_name)
        add_executable(${test_name} Tests/Runtime/${test_case}.cpp)
        target_link_libraries(${test_name} PRIVATE GPlatformCoreEngineRuntime Engine::Engine)
        foreach(mode IN ITEMS unit integration concurrency stress recovery security)
            add_test(NAME ${test_name}_${mode} COMMAND ${test_name} ${mode})
        endforeach()
        if(test_case STREQUAL "LifecycleOrchestrationTests")
            add_test(NAME lifecycleorchestration_pending_shutdown
                COMMAND lifecycleorchestration pending-shutdown)
            add_test(NAME lifecycleorchestration_pending_init_failure
                COMMAND lifecycleorchestration pending-init-failure)
        endif()
    endforeach()
    add_executable(core_engine_runtime_integration Tests/Integration/RuntimeIntegrationTests.cpp)
    target_link_libraries(core_engine_runtime_integration PRIVATE GPlatformCoreEngineRuntime Engine::Engine)
    add_test(NAME core_engine_runtime_integration COMMAND core_engine_runtime_integration)
endif()
