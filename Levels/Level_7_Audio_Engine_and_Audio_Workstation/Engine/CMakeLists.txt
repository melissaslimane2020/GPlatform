# GPlatform Audio is a standalone library. Its public API is platform-neutral;
# miniaudio selects/implements the native device backend for the target toolchain.
include(GNUInstallDirs)

# miniaudio is supplied only by the repository's pinned vcpkg manifest. Never
# fall back to an arbitrary system or developer-local miniaudio.h.
if(NOT DEFINED VCPKG_INSTALLED_DIR OR VCPKG_INSTALLED_DIR STREQUAL ""
        OR NOT DEFINED VCPKG_TARGET_TRIPLET OR VCPKG_TARGET_TRIPLET STREQUAL "")
    message(FATAL_ERROR
        "GPlatformAudio requires the vcpkg manifest toolchain. Configure with the repository's vcpkg toolchain so miniaudio 0.11.26 is restored from the pinned baseline.")
endif()
set(_gplatform_miniaudio_expected_include_dir
    "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include")
if(DEFINED GPLATFORM_MINIAUDIO_INCLUDE_DIR
        AND NOT GPLATFORM_MINIAUDIO_INCLUDE_DIR STREQUAL "")
    file(REAL_PATH "${GPLATFORM_MINIAUDIO_INCLUDE_DIR}" _gplatform_miniaudio_supplied_dir)
    file(REAL_PATH "${_gplatform_miniaudio_expected_include_dir}" _gplatform_miniaudio_expected_real_dir)
    if(NOT _gplatform_miniaudio_supplied_dir STREQUAL _gplatform_miniaudio_expected_real_dir)
        message(FATAL_ERROR
            "GPLATFORM_MINIAUDIO_INCLUDE_DIR must resolve to the pinned vcpkg triplet include directory; arbitrary local headers are not accepted.")
    endif()
endif()
set(GPLATFORM_MINIAUDIO_INCLUDE_DIR "${_gplatform_miniaudio_expected_include_dir}"
    CACHE PATH "Pinned vcpkg miniaudio include directory" FORCE)
if(NOT EXISTS "${GPLATFORM_MINIAUDIO_INCLUDE_DIR}/miniaudio.h")
    message(FATAL_ERROR
        "Pinned miniaudio 0.11.26 was not found at ${GPLATFORM_MINIAUDIO_INCLUDE_DIR}. Restore vcpkg manifest dependencies before configuring GPlatformAudio.")
endif()

# Verify the actual header version as a second line of defense against stale,
# modified, or mismatched vcpkg installed trees.
file(STRINGS "${GPLATFORM_MINIAUDIO_INCLUDE_DIR}/miniaudio.h"
    _gplatform_miniaudio_version_definitions
    REGEX "^#define MA_VERSION_(MAJOR|MINOR|REVISION)[ ]+[0-9]+$")
foreach(_component IN ITEMS MAJOR MINOR REVISION)
    string(REGEX MATCH
        "#define MA_VERSION_${_component}[ ]+([0-9]+)"
        _gplatform_miniaudio_version_match
        "${_gplatform_miniaudio_version_definitions}")
    if(NOT _gplatform_miniaudio_version_match)
        message(FATAL_ERROR
            "Could not read MA_VERSION_${_component} from the pinned miniaudio.h.")
    endif()
    set("_gplatform_miniaudio_${_component}" "${CMAKE_MATCH_1}")
endforeach()
if(NOT _gplatform_miniaudio_MAJOR EQUAL 0
        OR NOT _gplatform_miniaudio_MINOR EQUAL 11
        OR NOT _gplatform_miniaudio_REVISION EQUAL 26)
    message(FATAL_ERROR
        "GPlatform requires miniaudio 0.11.26; found ${_gplatform_miniaudio_MAJOR}.${_gplatform_miniaudio_MINOR}.${_gplatform_miniaudio_REVISION}. Update the dependency policy and vcpkg pins together.")
endif()

set(GPLATFORM_MEMORY_RESOURCES_INCLUDE_DIR
    "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/MemoryResources/include")

# The static engine target owns the native C++ API only. The C ABI is deliberately
# emitted by GPlatformAudioScripting, preventing the same exported C symbols from
# being present in both the static engine archive and the scripting shared library.
add_library(GPlatformAudio STATIC
    "${GPLATFORM_AUDIO_VOICE_MANAGEMENT_SOURCE}"
    "${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/src/Audio/AudioCapture.cpp"
)
add_library(GPlatform::Audio ALIAS GPlatformAudio)
set_target_properties(GPlatformAudio PROPERTIES EXPORT_NAME Audio POSITION_INDEPENDENT_CODE ON)

# Shared C ABI library for Lua/Python/C# and other FFI-based scripting hosts.
# It links the same engine implementation instead of maintaining a second audio backend.
add_library(GPlatformAudioScripting SHARED
    "${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/src/Audio/AudioPlaybackC.cpp"
)
target_link_libraries(GPlatformAudioScripting PRIVATE GPlatformAudio)
target_include_directories(GPlatformAudioScripting PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_features(GPlatformAudioScripting PUBLIC cxx_std_20)
set_target_properties(GPlatformAudioScripting PROPERTIES
    OUTPUT_NAME GPlatformAudioScripting
    EXPORT_NAME AudioScripting
    WINDOWS_EXPORT_ALL_SYMBOLS ON
)

target_include_directories(GPlatformAudio
    PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/VoiceManagement/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/AudioDeviceRecovery/include>
        $<BUILD_INTERFACE:${GPLATFORM_MEMORY_RESOURCES_INCLUDE_DIR}>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE "${GPLATFORM_MINIAUDIO_INCLUDE_DIR}"
)
target_compile_features(GPlatformAudio PUBLIC cxx_std_20)
# AudioEngine.hpp includes all four public module contracts below. Keep those
# dependencies PUBLIC so build-tree and installed consumers receive their include
# directories and link requirements transitively from GPlatform::Audio.
target_link_libraries(GPlatformAudio PUBLIC
    GPlatform::AudioDSP
    GPlatform::AudioAutomation
    GPlatform::AudioDeviceRecovery
    GPlatform::AudioQualityDiagnostics
)

# Real-time callbacks deliberately contain no platform tracing or thread naming.

# miniaudio includes Windows headers; keep their legacy min/max macros out of
# the public C++ audio headers and all consumers of this target.
if(WIN32)
    target_compile_definitions(GPlatformAudio PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

if(WIN32)
    target_link_libraries(GPlatformAudio PUBLIC winmm ole32 propsys uuid)
elseif(ANDROID)
    find_library(GPLATFORM_OPENSL_LIBRARY OpenSLES REQUIRED)
    target_link_libraries(GPlatformAudio PUBLIC ${GPLATFORM_OPENSL_LIBRARY} android log)

elseif(APPLE)
    find_library(GPLATFORM_COREAUDIO_FRAMEWORK CoreAudio REQUIRED)
    find_library(GPLATFORM_AUDIOTOOLBOX_FRAMEWORK AudioToolbox REQUIRED)
    find_library(GPLATFORM_COREFOUNDATION_FRAMEWORK CoreFoundation REQUIRED)
    find_library(GPLATFORM_AUDIOUNIT_FRAMEWORK AudioUnit REQUIRED)
    target_link_libraries(GPlatformAudio PUBLIC
        ${GPLATFORM_COREAUDIO_FRAMEWORK}
        ${GPLATFORM_AUDIOTOOLBOX_FRAMEWORK}
        ${GPLATFORM_COREFOUNDATION_FRAMEWORK}
        ${GPLATFORM_AUDIOUNIT_FRAMEWORK}
    )
elseif(UNIX)
    find_package(Threads REQUIRED)
    target_link_libraries(GPlatformAudio PUBLIC Threads::Threads ${CMAKE_DL_LIBS} m)
endif()

if(ANDROID)
    add_library(GPlatformAndroidAudio SHARED
        "${CMAKE_CURRENT_SOURCE_DIR}/src/Audio/AndroidAudioDeviceC.cpp")
    set_target_properties(GPlatformAndroidAudio PROPERTIES
        OUTPUT_NAME gplatform_audio
        POSITION_INDEPENDENT_CODE ON)
    target_compile_features(GPlatformAndroidAudio PRIVATE cxx_std_20)
    target_link_libraries(GPlatformAndroidAudio PRIVATE GPlatformAudio)
    target_compile_options(GPlatformAndroidAudio PRIVATE -Wall -Wextra -Wpedantic)
    target_link_options(GPlatformAndroidAudio PRIVATE "-Wl,-z,max-page-size=16384")
endif()

if(MSVC)
    target_compile_options(GPlatformAudio PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(DEFINED GPLATFORM_MSVC_RUNTIME_LIBRARY)
        set_property(TARGET GPlatformAudio PROPERTY MSVC_RUNTIME_LIBRARY "${GPLATFORM_MSVC_RUNTIME_LIBRARY}")
    endif()
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(GPlatformAudio PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(GPLATFORM_AUDIO_BUILD_TESTS)
    enable_testing()
    add_executable(GPlatformAudioStandaloneTests
        "${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/tests/Audio/AudioStandaloneTests.cpp"
    )
    # Native C++ API comes from the static engine; the C ABI is consumed only
    # through its designated shared scripting library.
    target_link_libraries(GPlatformAudioStandaloneTests PRIVATE
        GPlatformAudio
        GPlatformAudioScripting
    )
    if(MSVC)
        target_compile_options(GPlatformAudioStandaloneTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(GPlatformAudioStandaloneTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME GPlatform.AudioStandalone COMMAND GPlatformAudioStandaloneTests)

    add_executable(GPlatformAudioStableIdentityTests
        "${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/tests/Audio/AudioStableIdentityTests.cpp"
    )
    target_link_libraries(GPlatformAudioStableIdentityTests PRIVATE
        GPlatformAudio
        GPlatformAudioScripting
    )
    if(MSVC)
        target_compile_options(GPlatformAudioStableIdentityTests PRIVATE /W4 /permissive- /UNDEBUG)
    else()
        target_compile_options(GPlatformAudioStableIdentityTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.AudioStableIdentity COMMAND GPlatformAudioStableIdentityTests)

    add_executable(GPlatformAudioCaptureContractTests
        "${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/tests/Audio/AudioCaptureContractTests.cpp"
    )
    target_link_libraries(GPlatformAudioCaptureContractTests PRIVATE GPlatformAudio)
    if(MSVC)
        target_compile_options(GPlatformAudioCaptureContractTests PRIVATE /W4 /permissive- /UNDEBUG)
    else()
        target_compile_options(GPlatformAudioCaptureContractTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.AudioCaptureContract COMMAND GPlatformAudioCaptureContractTests)
    set_tests_properties(GPlatform.AudioCaptureContract PROPERTIES
        LABELS "audio;capture;contract;unit")

    # Exercise the platform-neutral device contract independently of hardware.
    add_executable(GPlatformAudioDeviceBackendContractTests
        "${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/tests/Audio/AudioDeviceBackendContractTests.cpp"
    )
    target_link_libraries(GPlatformAudioDeviceBackendContractTests PRIVATE GPlatformAudio)
    if(MSVC)
        target_compile_options(GPlatformAudioDeviceBackendContractTests PRIVATE /W4 /permissive- /UNDEBUG)
    else()
        target_compile_options(GPlatformAudioDeviceBackendContractTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.AudioDeviceBackendContract COMMAND GPlatformAudioDeviceBackendContractTests)
    set_tests_properties(GPlatform.AudioDeviceBackendContract PROPERTIES
        LABELS "audio;device;backend;contract;unit")

    # Platform-neutral clock drift estimator and ASRC ratio qualification.
    add_executable(GPlatformAudioClockDriftCompensatorTests
        "${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/tests/Audio/AudioClockDriftCompensatorTests.cpp"
    )
    target_include_directories(GPlatformAudioClockDriftCompensatorTests PRIVATE
        "${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/VoiceManagement/include")
    target_compile_features(GPlatformAudioClockDriftCompensatorTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(GPlatformAudioClockDriftCompensatorTests PRIVATE /W4 /permissive- /UNDEBUG)
    else()
        target_compile_options(GPlatformAudioClockDriftCompensatorTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.AudioClockDriftCompensator COMMAND GPlatformAudioClockDriftCompensatorTests)
    set_tests_properties(GPlatform.AudioClockDriftCompensator PROPERTIES LABELS "audio;clock;drift;asrc;unit")

    add_executable(GPlatformAudioCommandQueueTests
        "${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/tests/Audio/AudioCommandQueueTests.cpp"
    )
    target_include_directories(GPlatformAudioCommandQueueTests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/include")
    find_package(Threads REQUIRED)
    target_link_libraries(GPlatformAudioCommandQueueTests PRIVATE Threads::Threads)
    target_compile_features(GPlatformAudioCommandQueueTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(GPlatformAudioCommandQueueTests PRIVATE /W4 /permissive- /UNDEBUG)
    else()
        target_compile_options(GPlatformAudioCommandQueueTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.AudioCommandQueue COMMAND GPlatformAudioCommandQueueTests)
    set_tests_properties(GPlatform.AudioCommandQueue PROPERTIES
        LABELS "audio;queue;mpsc;concurrency;unit")

    add_test(NAME GPlatform.AudioRealtimeCallbackContract
        COMMAND ${CMAKE_COMMAND}
            -DGPLATFORM_AUDIO_ENGINE_SOURCE=${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/VoiceManagement/src/Audio/AudioEngine.cpp
            -DGPLATFORM_AUDIO_DSP_HEADER=${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/AudioDSP/include/GPlatform/AudioDSP/AudioDspChain.hpp
            -DGPLATFORM_AUDIO_DIAGNOSTICS_SOURCE=${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/AudioQualityDiagnostics/src/AudioQualityDiagnostics.cpp
            -DGPLATFORM_AUDIO_COMMAND_QUEUE_HEADER=${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/include/GPlatform/Audio/AudioCommandQueue.hpp
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/VerifyRealtimeCallbackContract.cmake)
    set_tests_properties(GPlatform.AudioRealtimeCallbackContract PROPERTIES
        LABELS "audio;realtime;callback;static-contract")

    # Link against the shared scripting target to prove that the C ABI symbols
    # are provided by the shared library, not duplicated in GPlatformAudio STATIC.
    add_executable(GPlatformAudioCAbiLinkTests
        "${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/tests/Audio/AudioPlaybackCAbiLinkTests.cpp"
    )
    target_link_libraries(GPlatformAudioCAbiLinkTests PRIVATE GPlatformAudioScripting)
    if(MSVC)
        target_compile_options(GPlatformAudioCAbiLinkTests PRIVATE /W4 /permissive- /UNDEBUG)
    else()
        target_compile_options(GPlatformAudioCAbiLinkTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.AudioCAbiLink COMMAND GPlatformAudioCAbiLinkTests)
    set_tests_properties(GPlatform.AudioCAbiLink PROPERTIES
        LABELS "audio;c-abi;link;contract")
    # The same executable is intended to run under each supported platform
    # toolchain (Desktop and Android) as the shared playback conformance suite.
    set_tests_properties(GPlatform.AudioStandalone PROPERTIES
        LABELS "audio;cross-platform;conformance")

    # VoiceManagement owns deterministic policy, frame-clock and frame-quantization
    # unit tests. Configure them only after the production GPlatformAudio target exists.
    add_subdirectory(
        "${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/VoiceManagement/tests/Unit"
        "${CMAKE_CURRENT_BINARY_DIR}/VoiceManagementUnitTests")
    add_subdirectory(
        "${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/VoiceManagement/tests/Concurrency"
        "${CMAKE_CURRENT_BINARY_DIR}/VoiceManagementConcurrencyTests")
endif()

# Install the complete public header trees for Engine and its Foundation memory
# dependency. This preserves every transitive include used by the public API.
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
install(DIRECTORY "${GPLATFORM_MEMORY_RESOURCES_INCLUDE_DIR}/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
