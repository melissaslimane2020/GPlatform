cmake_minimum_required(VERSION 3.25)

# System 81 is the sole owner of Windows screen capture and recording.
add_subdirectory(FrameTiming)
add_subdirectory(MP4Validation)

add_library(GPlatformScreenRecorder STATIC
    src/ScreenRecorder.cpp
)
add_library(GPlatform::ScreenRecorder ALIAS GPlatformScreenRecorder)

target_include_directories(GPlatformScreenRecorder
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
target_compile_definitions(GPlatformScreenRecorder PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_features(GPlatformScreenRecorder PUBLIC cxx_std_20)
target_link_libraries(GPlatformScreenRecorder
    PUBLIC
        GPlatformFrameTiming
        GPlatformMP4Validation
        GPlatform::Audio
        d3d11
        dxgi
        mfplat
        mfreadwrite
        mfuuid
        ole32
        propsys
        uuid
)

if(MSVC)
    target_compile_options(GPlatformScreenRecorder PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
endif()

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformScreenRecorderConfigTests
        tests/ScreenRecorderConfigTests.cpp
    )
    target_link_libraries(GPlatformScreenRecorderConfigTests PRIVATE GPlatformScreenRecorder)
    target_compile_options(GPlatformScreenRecorderConfigTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.ScreenRecorderConfig COMMAND GPlatformScreenRecorderConfigTests)
endif()
