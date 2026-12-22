# System 59 — Audio Engine and Audio Workstation
# This level is the sole build and source ownership boundary for audio.
include(GNUInstallDirs)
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


# Publish one relocatable package for the complete audio surface. Every target
# referenced by GPlatform::Audio's PUBLIC interface is part of the same export set.
include(CMakePackageConfigHelpers)

set_target_properties(GPlatformAudioDSP PROPERTIES EXPORT_NAME AudioDSP)
set_target_properties(GPlatformAudioDeviceRecovery PROPERTIES EXPORT_NAME AudioDeviceRecovery)
set_target_properties(GPlatformAudioAutomation PROPERTIES EXPORT_NAME AudioAutomation)
set_target_properties(GPlatformAudioMixing PROPERTIES EXPORT_NAME AudioMixing)
set_target_properties(GPlatformAudioWorkstation PROPERTIES EXPORT_NAME AudioWorkstation)

install(TARGETS
    GPlatformAudio
    GPlatformAudioScripting
    GPlatformAudioDSP
    GPlatformAudioAutomation
    GPlatformAudioDeviceRecovery
    GPlatformAudioQualityDiagnostics
    GPlatformAudioMixing
    GPlatformAudioWorkstation
    EXPORT GPlatformAudioTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

# Android's native C ABI shim is a separately consumable runtime artifact. Add it
# to the same export only on NDK builds, where the target is actually defined.
if(TARGET GPlatformAndroidAudio)
    set_target_properties(GPlatformAndroidAudio PROPERTIES EXPORT_NAME AndroidAudio)
    install(TARGETS GPlatformAndroidAudio
        EXPORT GPlatformAudioTargets
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    )
endif()

set(_gplatform_audio_cmake_install_dir "${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformAudio")
configure_package_config_file(
    "${PROJECT_SOURCE_DIR}/cmake/GPlatformAudioConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/GPlatformAudioConfig.cmake"
    INSTALL_DESTINATION "${_gplatform_audio_cmake_install_dir}"
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/GPlatformAudioConfigVersion.cmake"
    VERSION "${PROJECT_VERSION}"
    COMPATIBILITY SameMajorVersion
)
install(EXPORT GPlatformAudioTargets
    FILE GPlatformAudioTargets.cmake
    NAMESPACE GPlatform::
    DESTINATION "${_gplatform_audio_cmake_install_dir}"
)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/GPlatformAudioConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/GPlatformAudioConfigVersion.cmake"
    DESTINATION "${_gplatform_audio_cmake_install_dir}"
)

# Exercise the actual install tree in an isolated consumer project. The test is
# enabled for audio-only configurations so it never attempts to install unrelated
# editor/runtime products as part of this package contract.
if(GPLATFORM_AUDIO_ONLY_BUILD AND GPLATFORM_AUDIO_BUILD_TESTS)
    add_test(NAME GPlatform.AudioInstallExport
        COMMAND "${CMAKE_COMMAND}"
            "-DGPLATFORM_AUDIO_TEST_BINARY_DIR=${PROJECT_BINARY_DIR}"
            "-DGPLATFORM_AUDIO_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
            "-DGPLATFORM_AUDIO_TEST_CONFIG=$<CONFIG>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/Engine/CMakeTests/VerifyInstallExport.cmake"
    )
endif()
