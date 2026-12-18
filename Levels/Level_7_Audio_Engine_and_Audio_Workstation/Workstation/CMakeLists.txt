# System 90 — Audio Workstation playback-control contract.
# Presentation stays in Level 10; this target owns the reusable audio-facing API.
add_library(GPlatformAudioWorkstation INTERFACE)
add_library(GPlatform::AudioWorkstation ALIAS GPlatformAudioWorkstation)

target_include_directories(GPlatformAudioWorkstation
    INTERFACE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
target_compile_features(GPlatformAudioWorkstation INTERFACE cxx_std_20)
target_link_libraries(GPlatformAudioWorkstation INTERFACE GPlatformRuntime)
