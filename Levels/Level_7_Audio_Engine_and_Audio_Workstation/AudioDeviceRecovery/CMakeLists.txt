# System 66 — Audio Device Recovery
include(GNUInstallDirs)

add_library(GPlatformAudioDeviceRecovery STATIC src/AudioDeviceRecovery.cpp)
add_library(GPlatform::AudioDeviceRecovery ALIAS GPlatformAudioDeviceRecovery)
target_include_directories(GPlatformAudioDeviceRecovery
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_features(GPlatformAudioDeviceRecovery PUBLIC cxx_std_20)
if(MSVC)
    target_compile_options(GPlatformAudioDeviceRecovery PRIVATE /W4 /permissive-)
else()
    target_compile_options(GPlatformAudioDeviceRecovery PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(GPLATFORM_AUDIO_BUILD_TESTS)
    add_executable(GPlatformAudioDeviceRecoveryTests tests/AudioDeviceRecoveryTests.cpp)
    target_link_libraries(GPlatformAudioDeviceRecoveryTests PRIVATE GPlatform::AudioDeviceRecovery)
    if(MSVC)
        target_compile_options(GPlatformAudioDeviceRecoveryTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(GPlatformAudioDeviceRecoveryTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME GPlatform.AudioDeviceRecovery COMMAND GPlatformAudioDeviceRecoveryTests)
    set_tests_properties(GPlatform.AudioDeviceRecovery PROPERTIES LABELS "audio;device;recovery;unit")
endif()

install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/Audio/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform/Audio")
