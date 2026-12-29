add_library(GPlatformLevel1TracingProfiling
    src/Tracing/Tracing.cpp
    src/Profiling/Profiler.cpp
    src/Telemetry/Telemetry.cpp
    src/Export/ChromeTraceExporter.cpp
    Engine/src/Diagnostics/Profiler.cpp
    Engine/src/Diagnostics/Trace.cpp
    Engine/src/Diagnostics/ContinuousPerformanceIntelligence.cpp
)
add_library(GPlatform::Level1::TracingProfiling ALIAS GPlatformLevel1TracingProfiling)
set_target_properties(GPlatformLevel1TracingProfiling PROPERTIES EXPORT_NAME TracingProfiling)
target_compile_features(GPlatformLevel1TracingProfiling PUBLIC cxx_std_20)
target_include_directories(GPlatformLevel1TracingProfiling
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Engine/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/LoggingDiagnostics/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/EngineRuntime/StandaloneEngine/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(GPlatformLevel1TracingProfiling PUBLIC
    $<BUILD_INTERFACE:GPlatformDiagnostics>
    $<INSTALL_INTERFACE:GPlatform::Diagnostics>
    GPlatformJobSystem
    $<BUILD_INTERFACE:GPlatformLevel1EventBus>
    $<INSTALL_INTERFACE:GPlatform::Events>
    $<BUILD_INTERFACE:GPlatformLevel1MemoryResources>
    $<INSTALL_INTERFACE:EngineMemory::EngineMemory>
)
if(MSVC)
    target_compile_options(GPlatformLevel1TracingProfiling PRIVATE /W4 /permissive- /Zc:__cplusplus)
else()
    target_compile_options(GPlatformLevel1TracingProfiling PRIVATE -Wall -Wextra -Wpedantic)
endif()
install(TARGETS GPlatformLevel1TracingProfiling EXPORT GPlatformRuntimeTargets)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY Engine/include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformTracingProfilingContractTests
        tests/TracingProfilingContractTests.cpp
    )
    target_link_libraries(GPlatformTracingProfilingContractTests
        PRIVATE GPlatformLevel1TracingProfiling
    )
    target_compile_features(GPlatformTracingProfilingContractTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(GPlatformTracingProfilingContractTests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(GPlatformTracingProfilingContractTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.TracingProfiling.Contracts
        COMMAND GPlatformTracingProfilingContractTests
    )
    set_tests_properties(GPlatform.TracingProfiling.Contracts PROPERTIES
        LABELS "foundation;diagnostics;tracing;profiling;concurrency;integration;job-system;event-bus;memory"
        TIMEOUT 60
    )

    add_executable(GPlatformTracingProfilingLoadBenchmark
        tests/TracingProfilingLoadBenchmark.cpp
    )
    target_link_libraries(GPlatformTracingProfilingLoadBenchmark
        PRIVATE GPlatformLevel1TracingProfiling
    )
    target_compile_features(GPlatformTracingProfilingLoadBenchmark PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(GPlatformTracingProfilingLoadBenchmark PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(GPlatformTracingProfilingLoadBenchmark PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.TracingProfiling.LoadBenchmark
        COMMAND GPlatformTracingProfilingLoadBenchmark --iterations 5000 --max-threads 2
    )
    set_tests_properties(GPlatform.TracingProfiling.LoadBenchmark PROPERTIES
        LABELS "performance;tracing;load;percentiles"
        TIMEOUT 120
    )
endif()
