# Concurrency tests owned by VoiceManagement.
add_executable(GPlatformVoiceManagementConcurrencyTests
    "${CMAKE_CURRENT_SOURCE_DIR}/AudioFrameClockConcurrencyTests.cpp")
target_link_libraries(GPlatformVoiceManagementConcurrencyTests PRIVATE GPlatformAudio)
target_compile_features(GPlatformVoiceManagementConcurrencyTests PRIVATE cxx_std_20)
if(MSVC)
    target_compile_options(GPlatformVoiceManagementConcurrencyTests PRIVATE /W4 /permissive- /UNDEBUG)
else()
    target_compile_options(GPlatformVoiceManagementConcurrencyTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
endif()
add_test(NAME GPlatform.VoiceManagement.Concurrency
    COMMAND GPlatformVoiceManagementConcurrencyTests)
set_tests_properties(GPlatform.VoiceManagement.Concurrency PROPERTIES
    LABELS "audio;voice-management;concurrency;clock")
