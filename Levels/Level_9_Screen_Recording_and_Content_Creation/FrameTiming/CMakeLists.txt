cmake_minimum_required(VERSION 3.25)

# System 84 is the sole owner of the monotonic frame clock and timestamp math.
add_library(GPlatformFrameTiming STATIC
    src/FrameTiming.cpp
)
add_library(GPlatform::FrameTiming ALIAS GPlatformFrameTiming)

target_include_directories(GPlatformFrameTiming
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
target_compile_features(GPlatformFrameTiming PUBLIC cxx_std_20)

if(MSVC)
    target_compile_options(GPlatformFrameTiming PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
endif()

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformFrameTimingTests
        tests/FrameTimingTests.cpp
    )
    target_link_libraries(GPlatformFrameTimingTests PRIVATE GPlatformFrameTiming)
    target_compile_options(GPlatformFrameTimingTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.FrameTiming COMMAND GPlatformFrameTimingTests)

    add_executable(GPlatformFrameTimingPropertyTests
        tests/FrameTimingPropertyTests.cpp
    )
    target_link_libraries(GPlatformFrameTimingPropertyTests PRIVATE GPlatform::FrameTiming)
    target_compile_options(GPlatformFrameTimingPropertyTests
        PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG
    )
    add_test(NAME GPlatform.FrameTimingProperty COMMAND GPlatformFrameTimingPropertyTests)
    set_tests_properties(GPlatform.FrameTimingProperty PROPERTIES
        LABELS "property;unit;timing;screen-recording"
    )
endif()
