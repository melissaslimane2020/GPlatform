# System 59 — Audio Engine and Audio Workstation
# This level is the sole build and source ownership boundary for audio.
add_subdirectory(AudioAutomation)
add_subdirectory(AudioDSP)
# System 65 owns the voice-management implementation and public engine header.
add_subdirectory(VoiceManagement)
# System 66 must be defined before Engine links its public target.
add_subdirectory(AudioDeviceRecovery)
# System 67 owns DSP quality metrics and PCM artifact diagnostics.
add_subdirectory(AudioQualityDiagnostics)
add_subdirectory(Engine)

# System 90 workstation playback-control contracts are owned by Level 7.
# The editor presentation adapter remains in Level 10 and consumes this target.
if(NOT GPLATFORM_AUDIO_ONLY_BUILD)
    add_subdirectory(Workstation)
endif()
