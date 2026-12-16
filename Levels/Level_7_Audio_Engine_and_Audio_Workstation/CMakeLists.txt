# System 59 — Audio Engine and Audio Workstation
# This level is the sole build and source ownership boundary for audio.
add_subdirectory(AudioAutomation)
add_subdirectory(AudioDSP)
# System 65 owns the voice-management implementation and public engine header.
add_subdirectory(VoiceManagement)
add_subdirectory(Engine)

# System 66 — Audio Device Recovery (sole module owner)
add_subdirectory(AudioDeviceRecovery)
