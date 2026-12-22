include(GNUInstallDirs)

# System 65 — Voice Management
# The implementation remains part of the shared AudioEngine translation unit because
# voice allocation, scheduling, stealing and virtualization share its private state.
# This module owns that translation unit and its public engine header.
set(GPLATFORM_AUDIO_VOICE_MANAGEMENT_SOURCE
    "${CMAKE_CURRENT_LIST_DIR}/src/Audio/AudioEngine.cpp" PARENT_SCOPE)
set(GPLATFORM_AUDIO_VOICE_MANAGEMENT_INCLUDE_DIR
    "${CMAKE_CURRENT_LIST_DIR}/include" PARENT_SCOPE)


# System 65 owns the AudioEngine public header. Install it from its owner rather
# than relying on the Engine target to copy another system's interface.
install(FILES
    "${CMAKE_CURRENT_LIST_DIR}/include/GPlatform/Audio/AudioClock.hpp"
    "${CMAKE_CURRENT_LIST_DIR}/include/GPlatform/Audio/AudioFrameQuantization.hpp"
    "${CMAKE_CURRENT_LIST_DIR}/include/GPlatform/Audio/AudioClockDriftCompensator.hpp"
    "${CMAKE_CURRENT_LIST_DIR}/include/GPlatform/Audio/AudioEngine.hpp"
    "${CMAKE_CURRENT_LIST_DIR}/include/GPlatform/Audio/AudioVoicePriorityPolicy.hpp"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform/Audio")
