include(GNUInstallDirs)

add_library(GPlatformAudioQualityDiagnostics STATIC
    src/AudioQualityDiagnostics.cpp
)
add_library(GPlatform::AudioQualityDiagnostics ALIAS GPlatformAudioQualityDiagnostics)
target_include_directories(GPlatformAudioQualityDiagnostics PUBLIC
    $<BUILD_INTERFACE:\${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:\${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_features(GPlatformAudioQualityDiagnostics PUBLIC cxx_std_20)
set_target_properties(GPlatformAudioQualityDiagnostics PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    EXPORT_NAME AudioQualityDiagnostics
)

if(GPLATFORM_AUDIO_BUILD_TESTS)
    enable_testing()
    add_executable(GPlatformAudioQualityDiagnosticsTests tests/AudioQualityDiagnosticsTests.cpp)
    target_link_libraries(GPlatformAudioQualityDiagnosticsTests PRIVATE GPlatform::AudioQualityDiagnostics)
    if(MSVC)
        target_compile_options(GPlatformAudioQualityDiagnosticsTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(GPlatformAudioQualityDiagnosticsTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME GPlatform.AudioQualityDiagnostics COMMAND GPlatformAudioQualityDiagnosticsTests)
    set_tests_properties(GPlatform.AudioQualityDiagnostics PROPERTIES LABELS "audio;diagnostics;quality")
endif()

install(DIRECTORY "\${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/Audio/"
    DESTINATION "\${CMAKE_INSTALL_INCLUDEDIR}/GPlatform/Audio"
)
