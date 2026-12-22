# System 60 — Audio DSP module
include(GNUInstallDirs)

add_library(GPlatformAudioDSP INTERFACE)
add_library(GPlatform::AudioDSP ALIAS GPlatformAudioDSP)

target_include_directories(GPlatformAudioDSP INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_features(GPlatformAudioDSP INTERFACE cxx_std_20)

if(GPLATFORM_AUDIO_BUILD_TESTS)
    enable_testing()
    add_executable(GPlatformAudioDspTests tests/AudioDspChainTests.cpp)
    target_link_libraries(GPlatformAudioDspTests PRIVATE GPlatformAudioDSP)
    if(MSVC)
        target_compile_options(GPlatformAudioDspTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(GPlatformAudioDspTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME GPlatform.AudioDSP COMMAND GPlatformAudioDspTests)

    add_executable(GPlatformAudioEffectProcessingChainTests tests/AudioEffectProcessingChainTests.cpp)
    target_link_libraries(GPlatformAudioEffectProcessingChainTests PRIVATE GPlatformAudioDSP)
    if(MSVC)
        target_compile_options(GPlatformAudioEffectProcessingChainTests PRIVATE /W4 /permissive- /UNDEBUG)
    else()
        target_compile_options(GPlatformAudioEffectProcessingChainTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.AudioDSP.EffectProcessingChain COMMAND GPlatformAudioEffectProcessingChainTests)

    add_executable(GPlatformAudioPcmConverterTests tests/AudioPcmConverterTests.cpp)
    target_link_libraries(GPlatformAudioPcmConverterTests PRIVATE GPlatformAudioDSP)
    if(MSVC)
        target_compile_options(GPlatformAudioPcmConverterTests PRIVATE /W4 /permissive- /UNDEBUG)
    else()
        target_compile_options(GPlatformAudioPcmConverterTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.AudioDSP.PcmConverter COMMAND GPlatformAudioPcmConverterTests)

    add_executable(GPlatformAudioDspGraphExchangeTests tests/AudioDspGraphExchangeTests.cpp)
    target_link_libraries(GPlatformAudioDspGraphExchangeTests PRIVATE GPlatformAudioDSP)
    if(MSVC)
        target_compile_options(GPlatformAudioDspGraphExchangeTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(GPlatformAudioDspGraphExchangeTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME GPlatform.AudioDSP.GraphExchange COMMAND GPlatformAudioDspGraphExchangeTests)
endif()

install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/AudioDSP/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform/AudioDSP")
