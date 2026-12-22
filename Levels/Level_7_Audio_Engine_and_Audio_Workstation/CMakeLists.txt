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

# Desktop: rebuild the standalone audio package with every host generator whose
# build tool is installed, then install and compile/run a genuinely external consumer.
if(GPLATFORM_AUDIO_BUILD_TESTS AND NOT ANDROID)
    add_test(NAME GPlatform.AudioCMakeGeneratorMatrix
        COMMAND "${CMAKE_COMMAND}"
            "-DGPLATFORM_AUDIO_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
            "-DGPLATFORM_AUDIO_MATRIX_BINARY_DIR=${PROJECT_BINARY_DIR}/GPlatformAudioCMakeGeneratorMatrix"
            "-DGPLATFORM_AUDIO_MINIAUDIO_INCLUDE_DIR=${GPLATFORM_MINIAUDIO_INCLUDE_DIR}"
            "-DGPLATFORM_AUDIO_VCPKG_INSTALLED_DIR=${VCPKG_INSTALLED_DIR}"
            "-DGPLATFORM_AUDIO_VCPKG_TARGET_TRIPLET=${VCPKG_TARGET_TRIPLET}"
            "-DGPLATFORM_AUDIO_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
            "-DGPLATFORM_AUDIO_CXX_COMPILER_ID=${CMAKE_CXX_COMPILER_ID}"
            "-DGPLATFORM_AUDIO_PARENT_GENERATOR=${CMAKE_GENERATOR}"
            "-DGPLATFORM_AUDIO_PARENT_GENERATOR_PLATFORM=${CMAKE_GENERATOR_PLATFORM}"
            "-DGPLATFORM_AUDIO_PARENT_GENERATOR_TOOLSET=${CMAKE_GENERATOR_TOOLSET}"
            "-DGPLATFORM_AUDIO_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/Engine/CMakeTests/VerifyCMakeGeneratorMatrix.cmake"
    )
    set_tests_properties(GPlatform.AudioCMakeGeneratorMatrix PROPERTIES
        LABELS "audio;cmake;configure;build;install;consumer;generator-matrix"
        TIMEOUT 1800
    )
endif()

# Android: reconfigure/build the native graph with every NDK-compatible host
# generator whose build tool is installed, then install and consume the package.
if(ANDROID AND GPLATFORM_BUILD_TESTS)
    set(_gplatform_audio_android_abi "${ANDROID_ABI}")
    if(NOT _gplatform_audio_android_abi)
        set(_gplatform_audio_android_abi "${CMAKE_ANDROID_ARCH_ABI}")
    endif()
    set(_gplatform_audio_android_platform "${ANDROID_PLATFORM}")
    if(NOT _gplatform_audio_android_platform)
        set(_gplatform_audio_android_platform "${CMAKE_SYSTEM_VERSION}")
    endif()
    add_test(NAME GPlatform.AudioAndroidCMakeGeneratorMatrix
        COMMAND "${CMAKE_COMMAND}"
            "-DGPLATFORM_AUDIO_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
            "-DGPLATFORM_AUDIO_ANDROID_MATRIX_BINARY_DIR=${PROJECT_BINARY_DIR}/GPlatformAudioAndroidCMakeGeneratorMatrix"
            "-DGPLATFORM_AUDIO_ANDROID_NDK=${CMAKE_ANDROID_NDK}"
            "-DGPLATFORM_AUDIO_ANDROID_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}"
            "-DGPLATFORM_AUDIO_ANDROID_ABI=${_gplatform_audio_android_abi}"
            "-DGPLATFORM_AUDIO_ANDROID_PLATFORM=${_gplatform_audio_android_platform}"
            "-DGPLATFORM_AUDIO_ANDROID_VCPKG_CHAINLOAD_TOOLCHAIN_FILE=${VCPKG_CHAINLOAD_TOOLCHAIN_FILE}"
            "-DGPLATFORM_AUDIO_ANDROID_VCPKG_INSTALLED_DIR=${VCPKG_INSTALLED_DIR}"
            "-DGPLATFORM_AUDIO_ANDROID_VCPKG_TARGET_TRIPLET=${VCPKG_TARGET_TRIPLET}"
            "-DGPLATFORM_AUDIO_ANDROID_VCPKG_HOST_TRIPLET=${VCPKG_HOST_TRIPLET}"
            "-DGPLATFORM_AUDIO_ANDROID_PARENT_GENERATOR=${CMAKE_GENERATOR}"
            "-DGPLATFORM_AUDIO_ANDROID_PARENT_GENERATOR_PLATFORM=${CMAKE_GENERATOR_PLATFORM}"
            "-DGPLATFORM_AUDIO_ANDROID_PARENT_GENERATOR_TOOLSET=${CMAKE_GENERATOR_TOOLSET}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/Engine/CMakeTests/VerifyAndroidCMakeGeneratorMatrix.cmake"
    )
    set_tests_properties(GPlatform.AudioAndroidCMakeGeneratorMatrix PROPERTIES
        LABELS "audio;android;ndk;cmake;configure;build;install;consumer;generator-matrix"
        TIMEOUT 1800
    )
endif()

if(GPLATFORM_AUDIO_BUILD_TESTS)
    add_test(NAME GPlatform.AudioMiniaudioDependencyPolicy
        COMMAND "${CMAKE_COMMAND}"
            "-DGPLATFORM_AUDIO_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
            "-DGPLATFORM_AUDIO_POLICY_TEST_BINARY_DIR=${PROJECT_BINARY_DIR}/GPlatformAudioMiniaudioDependencyPolicy"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/Engine/CMakeTests/VerifyMiniaudioDependencyPolicy.cmake"
    )
    set_tests_properties(GPlatform.AudioMiniaudioDependencyPolicy PROPERTIES
        LABELS "audio;cmake;dependency;version;provenance;negative-test")
endif()
