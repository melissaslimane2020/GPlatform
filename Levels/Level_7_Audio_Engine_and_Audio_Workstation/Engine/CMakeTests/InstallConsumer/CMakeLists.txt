cmake_minimum_required(VERSION 3.25)
project(GPlatformAudioInstallConsumer LANGUAGES CXX)

include(CTest)
find_package(GPlatformAudio CONFIG REQUIRED)

add_executable(GPlatformAudioInstallConsumer main.cpp)
target_compile_features(GPlatformAudioInstallConsumer PRIVATE cxx_std_20)
target_link_libraries(GPlatformAudioInstallConsumer PRIVATE
    GPlatform::Audio
    GPlatform::AudioScripting
    GPlatform::AudioDSP
    GPlatform::AudioAutomation
    GPlatform::AudioDeviceRecovery
    GPlatform::AudioQualityDiagnostics
    GPlatform::AudioMixing
    GPlatform::AudioWorkstation
)

if(BUILD_TESTING)
    add_test(NAME GPlatformAudioInstalledConsumer COMMAND GPlatformAudioInstallConsumer)
endif()
