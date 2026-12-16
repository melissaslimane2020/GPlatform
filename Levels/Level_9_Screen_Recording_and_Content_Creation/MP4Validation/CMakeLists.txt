cmake_minimum_required(VERSION 3.25)

# System 85 is the sole owner of finalized MP4 validation.
add_library(GPlatformMP4Validation STATIC
    src/Mp4Validator.cpp
)
add_library(GPlatform::MP4Validation ALIAS GPlatformMP4Validation)

target_include_directories(GPlatformMP4Validation
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
target_compile_definitions(GPlatformMP4Validation PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_features(GPlatformMP4Validation PUBLIC cxx_std_20)
target_link_libraries(GPlatformMP4Validation PUBLIC mfplat mfreadwrite mfuuid)

if(MSVC)
    target_compile_options(GPlatformMP4Validation PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
endif()

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformMP4ValidationTests
        tests/MP4ValidationTests.cpp
    )
    target_link_libraries(GPlatformMP4ValidationTests PRIVATE GPlatformMP4Validation)
    target_compile_options(GPlatformMP4ValidationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.MP4Validation COMMAND GPlatformMP4ValidationTests)
endif()
