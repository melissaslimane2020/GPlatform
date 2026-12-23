add_executable(GPlatformAudioSubsystemIntegrationTests
    "${CMAKE_CURRENT_SOURCE_DIR}/AudioSubsystemAdapterIntegrationTests.cpp")
target_link_libraries(GPlatformAudioSubsystemIntegrationTests PRIVATE GPlatformSubsystemAdapters)
target_compile_features(GPlatformAudioSubsystemIntegrationTests PRIVATE cxx_std_20)
if(MSVC)
    target_compile_options(GPlatformAudioSubsystemIntegrationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
else()
    target_compile_options(GPlatformAudioSubsystemIntegrationTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
endif()
add_test(NAME GPlatform.AudioSubsystemAdapter.Integration
    COMMAND GPlatformAudioSubsystemIntegrationTests)
set_tests_properties(GPlatform.AudioSubsystemAdapter.Integration PROPERTIES
    LABELS "audio;integrations;dependency-graph;integration" TIMEOUT 60)
