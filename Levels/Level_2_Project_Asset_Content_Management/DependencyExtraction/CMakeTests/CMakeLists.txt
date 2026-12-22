# DependencyExtraction owns its contract tests and links its exported module target.
if(NOT GPLATFORM_BUILD_TESTS)
    return()
endif()

add_executable(GPlatformDependencyExtractionTests
    ${CMAKE_CURRENT_LIST_DIR}/../tests/DependencyExtractorRegistryTests.cpp
)
target_compile_features(GPlatformDependencyExtractionTests PRIVATE cxx_std_20)
target_compile_definitions(GPlatformDependencyExtractionTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformDependencyExtractionTests PRIVATE GPlatformDependencyExtraction)
if(MSVC)
    target_compile_options(GPlatformDependencyExtractionTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
else()
    target_compile_options(GPlatformDependencyExtractionTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
endif()
add_test(NAME GPlatform.DependencyExtraction COMMAND GPlatformDependencyExtractionTests)
set_tests_properties(GPlatform.DependencyExtraction PROPERTIES
    LABELS "assets;dependencies;format;security;integration"
    TIMEOUT 60
)
