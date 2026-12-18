# World System Scheduler (System 53) is owned by Level 3.
if(NOT TARGET GPlatformRuntime)
    message(FATAL_ERROR "SystemScheduler requires the GPlatformRuntime target.")
endif()

target_include_directories(GPlatformRuntime
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformSystemSchedulerTests
        tests/SystemSchedulerTests.cpp
    )
    target_link_libraries(GPlatformSystemSchedulerTests PRIVATE GPlatformRuntime)
    target_compile_options(GPlatformSystemSchedulerTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.SystemScheduler COMMAND GPlatformSystemSchedulerTests)
endif()
