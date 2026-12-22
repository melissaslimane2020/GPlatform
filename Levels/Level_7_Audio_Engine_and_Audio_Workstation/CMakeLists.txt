# System 59 — Audio Engine and Audio Workstation
# This level is the sole build and source ownership boundary for audio.
add_subdirectory(AudioAutomation)
add_subdirectory(AudioDSP)
# Production mixer graph, routing, sidechain, metering, mastering and offline WAV export.
add_subdirectory(AudioMixing)
# System 65 owns the voice-management implementation and public engine header.
add_subdirectory(VoiceManagement)
# System 66 must be defined before Engine links its public target.
add_subdirectory(AudioDeviceRecovery)
# System 67 owns DSP quality metrics and PCM artifact diagnostics.
add_subdirectory(AudioQualityDiagnostics)
add_subdirectory(Engine)

# System 90 owns the platform-independent, project-bound workstation session model.
# It remains available in audio-only builds; Level 10 consumes it for editor presentation.
add_subdirectory(Workstation)
