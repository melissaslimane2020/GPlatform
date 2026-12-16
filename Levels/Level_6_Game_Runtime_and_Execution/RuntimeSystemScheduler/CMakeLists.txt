# Runtime System Scheduler (System 53) is owned by Level 6.
if(NOT TARGET GPlatformRuntime)
    message(FATAL_ERROR "RuntimeSystemScheduler requires the GPlatformRuntime target.")
endif()

target_include_directories(GPlatformRuntime
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformRuntimeSystemSchedulerTests
        tests/SystemSchedulerTests.cpp
    )
    target_link_libraries(GPlatformRuntimeSystemSchedulerTests PRIVATE GPlatformRuntime)
    target_compile_options(GPlatformRuntimeSystemSchedulerTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.RuntimeSystemScheduler COMMAND GPlatformRuntimeSystemSchedulerTests)
endif()
