# Test targets owned by Level_1_Foundation / TracingProfiling; included only by the repository test configuration.

# Imported targets from sibling directories are not visible in this directory scope.
# Resolve the platform thread package here before linking the concurrency test.
find_package(Threads REQUIRED)

    add_executable(GPlatformTracingTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/TracingProfiling/tests/TracingTests.cpp
    )
    target_include_directories(GPlatformTracingTests BEFORE PRIVATE
        "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/TracingProfiling/include")
    target_compile_definitions(GPlatformTracingTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformTracingTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformTracingTests PRIVATE GPlatformDiagnostics GPlatformLevel1TracingProfiling)
    add_test(NAME GPlatform.Tracing COMMAND GPlatformTracingTests)
    set_tests_properties(GPlatform.Tracing PROPERTIES TIMEOUT 60)

    add_executable(GPlatformSceneProfilerTests ${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/TracingProfiling/tests/SceneProfilerTests.cpp)
    target_compile_definitions(GPlatformSceneProfilerTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformSceneProfilerTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformSceneProfilerTests PRIVATE GPlatformRuntime GPlatformLevel1TracingProfiling)
    add_test(NAME GPlatform.SceneProfiler COMMAND GPlatformSceneProfilerTests)
    set_tests_properties(GPlatform.SceneProfiler PROPERTIES LABELS "scene;profiling;diagnostics;integration" TIMEOUT 60)

    add_executable(GPlatformTracerConcurrencyTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/TracingProfiling/tests/TracerConcurrencyTests.cpp
    )
    target_include_directories(GPlatformTracerConcurrencyTests BEFORE PRIVATE
        "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/TracingProfiling/include")
    target_compile_definitions(GPlatformTracerConcurrencyTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformTracerConcurrencyTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformTracerConcurrencyTests PRIVATE GPlatformDiagnostics GPlatformLevel1TracingProfiling Threads::Threads)
    add_test(NAME GPlatform.TracerConcurrency COMMAND GPlatformTracerConcurrencyTests)
    set_tests_properties(GPlatform.TracerConcurrency PROPERTIES
        LABELS "tracing;concurrency;capacity;thread-safety" TIMEOUT 60)
