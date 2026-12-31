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

    add_executable(GPlatformScreenRecorderConfigContractTests
        tests/Unit/ScreenRecorderConfigContractTests.cpp
    )
    target_link_libraries(GPlatformScreenRecorderConfigContractTests PRIVATE GPlatformScreenRecorder)
    target_compile_options(GPlatformScreenRecorderConfigContractTests
        PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG
    )
    add_test(NAME GPlatform.ScreenRecorderConfigContract
        COMMAND GPlatformScreenRecorderConfigContractTests
    )
    set_tests_properties(GPlatform.ScreenRecorderConfigContract PROPERTIES
        LABELS "unit;contract;screen-recording"
    )

    add_executable(GPlatformScreenRecorderCaptureRegionPropertyTests
        tests/Property/ScreenRecorderCaptureRegionPropertyTests.cpp
    )
    target_link_libraries(GPlatformScreenRecorderCaptureRegionPropertyTests
        PRIVATE GPlatform::ScreenRecorder
    )
    target_compile_options(GPlatformScreenRecorderCaptureRegionPropertyTests
        PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG
    )
    add_test(NAME GPlatform.ScreenRecorderCaptureRegionProperty
        COMMAND GPlatformScreenRecorderCaptureRegionPropertyTests
    )
    set_tests_properties(GPlatform.ScreenRecorderCaptureRegionProperty PROPERTIES
        LABELS "property;unit;screen-recording"
    )

    add_executable(GPlatformScreenRecorderAudioCaptureIntegrationTests
        tests/Integration/ScreenRecorderAudioCaptureIntegrationTests.cpp
    )
    target_link_libraries(GPlatformScreenRecorderAudioCaptureIntegrationTests
        PRIVATE GPlatform::ScreenRecorder GPlatform::Audio
    )
    target_compile_options(GPlatformScreenRecorderAudioCaptureIntegrationTests
        PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG
    )
    add_test(NAME GPlatform.ScreenRecorderAudioCaptureIntegration
        COMMAND GPlatformScreenRecorderAudioCaptureIntegrationTests
    )
    set_tests_properties(GPlatform.ScreenRecorderAudioCaptureIntegration PROPERTIES
        LABELS "integration;hardware;audio;screen-recording"
        SKIP_RETURN_CODE 77
        RUN_SERIAL TRUE
        TIMEOUT 60
    )
endif()
