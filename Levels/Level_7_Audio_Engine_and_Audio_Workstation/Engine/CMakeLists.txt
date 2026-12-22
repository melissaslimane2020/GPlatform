# GPlatform Audio is a standalone library. Its public API is platform-neutral;
# miniaudio selects/implements the native device backend for the target toolchain.
include(GNUInstallDirs)

find_path(GPLATFORM_MINIAUDIO_INCLUDE_DIR NAMES miniaudio.h REQUIRED)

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
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/VoiceManagement/include>
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/include>
    $<BUILD_INTERFACE:${GPLATFORM_MEMORY_RESOURCES_INCLUDE_DIR}>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_features(GPlatformAudioScripting PUBLIC cxx_std_20)
set_target_properties(GPlatformAudioScripting PROPERTIES
    OUTPUT_NAME GPlatformAudioScripting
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
target_link_libraries(GPlatformAudio PUBLIC GPlatformAudioDSP GPlatform::AudioDeviceRecovery GPlatform::AudioQualityDiagnostics)

# The Profile export enables sampled audio callback trace sections; ordinary
# builds keep the Android audio callback free of Profiler instrumentation.
if(ANDROID AND GPLATFORM_ANDROID_TRACE_INSTRUMENTATION)
    target_compile_definitions(GPlatformAudio PRIVATE GPLATFORM_ANDROID_TRACE_INSTRUMENTATION=1)
endif()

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
endif()

install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/include/GPlatform/Audio/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform/Audio")
install(FILES "${GPLATFORM_MEMORY_RESOURCES_INCLUDE_DIR}/GPlatform/Audio/FixedMemoryPool.hpp"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform/Audio")
install(FILES "${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/VoiceManagement/include/GPlatform/Audio/AudioEngine.hpp"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform/Audio")
install(FILES "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/MemoryResources/include/Engine/Memory/IAllocator.hpp"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/Engine/Memory")
