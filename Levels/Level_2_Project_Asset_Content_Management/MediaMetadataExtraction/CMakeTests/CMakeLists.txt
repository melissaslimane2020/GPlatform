# MediaMetadataExtraction owns its metadata contract tests.
if(NOT GPLATFORM_BUILD_TESTS)
    return()
endif()

add_executable(GPlatformMediaMetadataExtractionTests
    ${CMAKE_CURRENT_LIST_DIR}/../tests/MediaMetadataExtractionTests.cpp
)
target_compile_features(GPlatformMediaMetadataExtractionTests PRIVATE cxx_std_20)
target_link_libraries(GPlatformMediaMetadataExtractionTests PRIVATE GPlatform::MediaMetadataExtraction)
if(MSVC)
    target_compile_options(GPlatformMediaMetadataExtractionTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
else()
    target_compile_options(GPlatformMediaMetadataExtractionTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
endif()
add_test(NAME GPlatform.MediaMetadataExtraction COMMAND GPlatformMediaMetadataExtractionTests)
set_tests_properties(GPlatform.MediaMetadataExtraction PROPERTIES
    LABELS "media;metadata;unit;security"
    TIMEOUT 60
)
