add_library(GPlatformMediaMetadataExtraction STATIC
    src/MediaMetadataExtractor.cpp
)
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
