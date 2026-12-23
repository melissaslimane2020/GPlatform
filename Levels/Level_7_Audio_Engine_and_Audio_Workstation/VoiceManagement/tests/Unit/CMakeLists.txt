# Unit tests owned by VoiceManagement. The target links the production audio
# library so this suite is built against the same public include/link contract.
add_executable(GPlatformVoiceManagementUnitTests
    "${CMAKE_CURRENT_SOURCE_DIR}/VoiceManagementUnitTests.cpp")
target_link_libraries(GPlatformVoiceManagementUnitTests PRIVATE GPlatformAudio)
target_compile_features(GPlatformVoiceManagementUnitTests PRIVATE cxx_std_20)
if(MSVC)
    target_compile_options(GPlatformVoiceManagementUnitTests PRIVATE /W4 /permissive- /UNDEBUG)
else()
    target_compile_options(GPlatformVoiceManagementUnitTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
endif()
add_test(NAME GPlatform.VoiceManagement.Unit
    COMMAND GPlatformVoiceManagementUnitTests)
set_tests_properties(GPlatform.VoiceManagement.Unit PROPERTIES
    LABELS "audio;voice-management;unit;policy;clock;concurrency")
