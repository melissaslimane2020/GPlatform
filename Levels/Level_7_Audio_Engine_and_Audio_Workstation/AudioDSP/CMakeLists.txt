# System 60 — Audio DSP module
add_library(GPlatformAudioDSP INTERFACE)
add_library(GPlatform::AudioDSP ALIAS GPlatformAudioDSP)

target_include_directories(GPlatformAudioDSP INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_features(GPlatformAudioDSP INTERFACE cxx_std_20)

install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/AudioDSP/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform/AudioDSP")
