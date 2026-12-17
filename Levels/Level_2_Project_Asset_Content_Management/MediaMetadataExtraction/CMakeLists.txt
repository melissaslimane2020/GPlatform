add_library(GPlatformMediaMetadataExtraction STATIC)
add_subdirectory(src)
add_library(GPlatform::MediaMetadataExtraction ALIAS GPlatformMediaMetadataExtraction)
set_target_properties(GPlatformMediaMetadataExtraction PROPERTIES EXPORT_NAME MediaMetadataExtraction)

target_include_directories(GPlatformMediaMetadataExtraction
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)
target_compile_features(GPlatformMediaMetadataExtraction PUBLIC cxx_std_20)
target_compile_definitions(GPlatformMediaMetadataExtraction PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformMediaMetadataExtraction
    PRIVATE
        ole32
        windowscodecs
        mfplat
        mfreadwrite
        mfuuid
        propsys
)

if(MSVC)
    target_compile_options(GPlatformMediaMetadataExtraction PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    set_property(TARGET GPlatformMediaMetadataExtraction PROPERTY
        MSVC_RUNTIME_LIBRARY "${GPLATFORM_MSVC_RUNTIME_LIBRARY}")
else()
    message(FATAL_ERROR "MediaMetadataExtraction currently requires the supported Windows/MSVC toolchain.")
endif()

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformMediaMetadataExtractionTests
        tests/MediaMetadataExtractionTests.cpp
    )
    target_link_libraries(GPlatformMediaMetadataExtractionTests
        PRIVATE GPlatform::MediaMetadataExtraction)
    if(MSVC)
        target_compile_options(GPlatformMediaMetadataExtractionTests
            PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    endif()
    add_test(NAME GPlatform.MediaMetadataExtraction
        COMMAND GPlatformMediaMetadataExtractionTests)
    set_tests_properties(GPlatform.MediaMetadataExtraction PROPERTIES
        LABELS "media;metadata;unit;security"
        TIMEOUT 60
    )
endif()

option(GPLATFORM_MEDIA_METADATA_BUILD_BENCHMARKS "Build the media metadata extraction benchmark executable" OFF)
option(GPLATFORM_MEDIA_METADATA_BUILD_FUZZER "Build the libFuzzer media input harness (Clang only)" OFF)
option(GPLATFORM_MEDIA_METADATA_ENABLE_SANITIZERS "Enable supported compiler sanitizers for this module" OFF)

if(GPLATFORM_MEDIA_METADATA_ENABLE_SANITIZERS)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(GPlatformMediaMetadataExtraction PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(GPlatformMediaMetadataExtraction INTERFACE -fsanitize=address,undefined)
    elseif(MSVC)
        target_compile_options(GPlatformMediaMetadataExtraction PRIVATE /fsanitize=address)
    else()
        message(FATAL_ERROR "Requested MediaMetadataExtraction sanitizers are unsupported by this compiler.")
    endif()
endif()

if(GPLATFORM_MEDIA_METADATA_BUILD_BENCHMARKS)
    add_executable(GPlatformMediaMetadataExtractionBenchmark benchmarks/MediaMetadataExtractionBenchmark.cpp)
    target_link_libraries(GPlatformMediaMetadataExtractionBenchmark PRIVATE GPlatform::MediaMetadataExtraction)
    target_compile_features(GPlatformMediaMetadataExtractionBenchmark PRIVATE cxx_std_20)
endif()

if(GPLATFORM_MEDIA_METADATA_BUILD_FUZZER)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "The media metadata fuzz harness requires Clang/libFuzzer.")
    endif()
    add_executable(GPlatformMediaMetadataExtractionFuzzer fuzz/MediaMetadataExtractionFuzzer.cpp)
    target_link_libraries(GPlatformMediaMetadataExtractionFuzzer PRIVATE GPlatform::MediaMetadataExtraction)
    target_compile_options(GPlatformMediaMetadataExtractionFuzzer PRIVATE -fsanitize=fuzzer,address,undefined -fno-omit-frame-pointer)
    target_link_options(GPlatformMediaMetadataExtractionFuzzer PRIVATE -fsanitize=fuzzer,address,undefined)
endif()
