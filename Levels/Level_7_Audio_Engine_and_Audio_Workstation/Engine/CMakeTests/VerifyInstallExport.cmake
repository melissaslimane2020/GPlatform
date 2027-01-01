if(NOT DEFINED GPLATFORM_AUDIO_TEST_BINARY_DIR OR NOT DEFINED GPLATFORM_AUDIO_SOURCE_DIR)
    message(FATAL_ERROR "Audio install/export test requires build and source directory arguments.")
endif()

set(_prefix "${GPLATFORM_AUDIO_TEST_BINARY_DIR}/GPlatformAudioInstallExport")
set(_consumer_build "${GPLATFORM_AUDIO_TEST_BINARY_DIR}/GPlatformAudioInstallConsumerBuild")
file(REMOVE_RECURSE "${_prefix}" "${_consumer_build}")

set(_install_command "${CMAKE_COMMAND}" --install "${GPLATFORM_AUDIO_TEST_BINARY_DIR}" --prefix "${_prefix}")
if(DEFINED GPLATFORM_AUDIO_TEST_CONFIG AND NOT GPLATFORM_AUDIO_TEST_CONFIG STREQUAL "")
    list(APPEND _install_command --config "${GPLATFORM_AUDIO_TEST_CONFIG}")
endif()
execute_process(COMMAND ${_install_command} RESULT_VARIABLE _install_result)
if(NOT _install_result EQUAL 0)
    message(FATAL_ERROR "GPlatform audio installation failed with exit code ${_install_result}.")
endif()

file(GLOB_RECURSE _export_files "${_prefix}/*/GPlatformAudioTargets.cmake")
if(NOT _export_files)
    message(FATAL_ERROR "GPlatformAudioTargets.cmake was not installed.")
endif()
list(GET _export_files 0 _export_file)
file(READ "${_export_file}" _export_content)
string(FIND "${_export_content}" "${GPLATFORM_AUDIO_SOURCE_DIR}" _source_path_position)
if(NOT _source_path_position EQUAL -1)
    message(FATAL_ERROR "Installed audio target export leaks the source tree path.")
endif()

foreach(_required_target IN ITEMS
        "GPlatform::Audio"
        "GPlatform::AudioScripting"
        "GPlatform::AudioDSP"
        "GPlatform::AudioAutomation"
        "GPlatform::AudioDeviceRecovery"
        "GPlatform::AudioQualityDiagnostics"
        "GPlatform::AudioMixing"
        "GPlatform::AudioWorkstation")
    string(FIND "${_export_content}" "${_required_target}" _target_position)
    if(_target_position EQUAL -1)
        message(FATAL_ERROR "Installed audio export is missing required target ${_required_target}.")
    endif()
endforeach()
if(GPLATFORM_AUDIO_TEST_EXPECT_ANDROID)
    string(FIND "${_export_content}" "GPlatform::AndroidAudio" _android_target_position)
    if(_android_target_position EQUAL -1)
        message(FATAL_ERROR "Android audio package export is missing GPlatform::AndroidAudio.")
    endif()
endif()

foreach(_required_header IN ITEMS
        "GPlatform/Audio/AudioEngine.hpp"
        "GPlatform/Audio/AudioPlaybackC.h"
        "GPlatform/Audio/AudioDeviceRecovery.hpp"
        "GPlatform/Audio/AudioQualityDiagnostics.hpp"
        "GPlatform/Audio/AudioWorkstationSession.hpp"
        "GPlatform/AudioDSP/AudioDspChain.hpp"
        "Engine/Memory/IAllocator.hpp")
    if(NOT EXISTS "${_prefix}/include/${_required_header}")
        message(FATAL_ERROR "Installed audio package is missing public/transitive header ${_required_header}.")
    endif()
endforeach()

set(_consumer_source "${GPLATFORM_AUDIO_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/CMakeTests/InstallConsumer")
set(_configure_command "${CMAKE_COMMAND}" -S "${_consumer_source}" -B "${_consumer_build}")
if(DEFINED GPLATFORM_AUDIO_TEST_GENERATOR AND NOT GPLATFORM_AUDIO_TEST_GENERATOR STREQUAL "")
    list(APPEND _configure_command -G "${GPLATFORM_AUDIO_TEST_GENERATOR}")
endif()
# Ninja and NMake are single-configuration generators. Match the Release
# configuration used to build/install the package so MSVC CRT and iterator
# debug settings agree between the package and its external consumer.
if(DEFINED GPLATFORM_AUDIO_TEST_GENERATOR
        AND NOT GPLATFORM_AUDIO_TEST_GENERATOR MATCHES "^(Visual Studio|Xcode|Ninja Multi-Config)")
    list(APPEND _configure_command "-DCMAKE_BUILD_TYPE=${GPLATFORM_AUDIO_TEST_CONFIG}")
endif()
if(DEFINED GPLATFORM_AUDIO_TEST_GENERATOR_PLATFORM AND NOT GPLATFORM_AUDIO_TEST_GENERATOR_PLATFORM STREQUAL "")
    list(APPEND _configure_command -A "${GPLATFORM_AUDIO_TEST_GENERATOR_PLATFORM}")
endif()
if(DEFINED GPLATFORM_AUDIO_TEST_GENERATOR_TOOLSET AND NOT GPLATFORM_AUDIO_TEST_GENERATOR_TOOLSET STREQUAL "")
    list(APPEND _configure_command -T "${GPLATFORM_AUDIO_TEST_GENERATOR_TOOLSET}")
endif()
if(DEFINED GPLATFORM_AUDIO_TEST_TOOLCHAIN_FILE AND NOT GPLATFORM_AUDIO_TEST_TOOLCHAIN_FILE STREQUAL "")
    list(APPEND _configure_command "-DCMAKE_TOOLCHAIN_FILE=${GPLATFORM_AUDIO_TEST_TOOLCHAIN_FILE}")
endif()
if(DEFINED GPLATFORM_AUDIO_TEST_ANDROID_NDK AND NOT GPLATFORM_AUDIO_TEST_ANDROID_NDK STREQUAL "")
    list(APPEND _configure_command "-DCMAKE_ANDROID_NDK=${GPLATFORM_AUDIO_TEST_ANDROID_NDK}")
endif()
if(DEFINED GPLATFORM_AUDIO_TEST_VCPKG_CHAINLOAD_TOOLCHAIN_FILE AND NOT GPLATFORM_AUDIO_TEST_VCPKG_CHAINLOAD_TOOLCHAIN_FILE STREQUAL "")
    list(APPEND _configure_command "-DVCPKG_CHAINLOAD_TOOLCHAIN_FILE=${GPLATFORM_AUDIO_TEST_VCPKG_CHAINLOAD_TOOLCHAIN_FILE}")
endif()
if(DEFINED GPLATFORM_AUDIO_TEST_VCPKG_TARGET_TRIPLET AND NOT GPLATFORM_AUDIO_TEST_VCPKG_TARGET_TRIPLET STREQUAL "")
    list(APPEND _configure_command "-DVCPKG_TARGET_TRIPLET=${GPLATFORM_AUDIO_TEST_VCPKG_TARGET_TRIPLET}")
endif()
if(DEFINED GPLATFORM_AUDIO_TEST_ANDROID_ABI AND NOT GPLATFORM_AUDIO_TEST_ANDROID_ABI STREQUAL "")
    list(APPEND _configure_command "-DANDROID_ABI=${GPLATFORM_AUDIO_TEST_ANDROID_ABI}")
endif()
if(DEFINED GPLATFORM_AUDIO_TEST_ANDROID_PLATFORM AND NOT GPLATFORM_AUDIO_TEST_ANDROID_PLATFORM STREQUAL "")
    list(APPEND _configure_command "-DANDROID_PLATFORM=${GPLATFORM_AUDIO_TEST_ANDROID_PLATFORM}")
endif()
if(DEFINED GPLATFORM_AUDIO_TEST_ANDROID_STL AND NOT GPLATFORM_AUDIO_TEST_ANDROID_STL STREQUAL "")
    list(APPEND _configure_command "-DANDROID_STL=${GPLATFORM_AUDIO_TEST_ANDROID_STL}")
endif()
if(DEFINED GPLATFORM_AUDIO_TEST_CXX_COMPILER AND NOT GPLATFORM_AUDIO_TEST_CXX_COMPILER STREQUAL ""
        AND NOT GPLATFORM_AUDIO_TEST_GENERATOR MATCHES "^(Visual Studio|Xcode)")
    list(APPEND _configure_command "-DCMAKE_CXX_COMPILER=${GPLATFORM_AUDIO_TEST_CXX_COMPILER}")
endif()
list(APPEND _configure_command "-DCMAKE_PREFIX_PATH=${_prefix}")

execute_process(COMMAND ${_configure_command} RESULT_VARIABLE _configure_result)
if(NOT _configure_result EQUAL 0)
    message(FATAL_ERROR "External installed-package consumer configuration failed with exit code ${_configure_result}.")
endif()

set(_build_command "${CMAKE_COMMAND}" --build "${_consumer_build}")
if(DEFINED GPLATFORM_AUDIO_TEST_CONFIG AND NOT GPLATFORM_AUDIO_TEST_CONFIG STREQUAL "")
    list(APPEND _build_command --config "${GPLATFORM_AUDIO_TEST_CONFIG}")
endif()
execute_process(COMMAND ${_build_command} RESULT_VARIABLE _build_result)
if(NOT _build_result EQUAL 0)
    message(FATAL_ERROR "External installed-package consumer build failed with exit code ${_build_result}.")
endif()

if(NOT GPLATFORM_AUDIO_TEST_CROSSCOMPILING)
    get_filename_component(_cmake_bin_dir "${CMAKE_COMMAND}" DIRECTORY)
    find_program(_ctest_executable NAMES ctest HINTS "${_cmake_bin_dir}" REQUIRED)
    set(_ctest_command "${_ctest_executable}" --test-dir "${_consumer_build}" --output-on-failure)
    if(DEFINED GPLATFORM_AUDIO_TEST_CONFIG AND NOT GPLATFORM_AUDIO_TEST_CONFIG STREQUAL "")
        list(APPEND _ctest_command -C "${GPLATFORM_AUDIO_TEST_CONFIG}")
    endif()
    if(WIN32)
        set(_runtime_path "${_prefix}/bin;$ENV{PATH}")
    else()
        set(_runtime_path "${_prefix}/bin:$ENV{PATH}")
    endif()
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E env
            "PATH=${_runtime_path}"
            "LD_LIBRARY_PATH=${_prefix}/lib:$ENV{LD_LIBRARY_PATH}"
            "DYLD_LIBRARY_PATH=${_prefix}/lib:$ENV{DYLD_LIBRARY_PATH}"
            ${_ctest_command}
        RESULT_VARIABLE _consumer_test_result)
    if(NOT _consumer_test_result EQUAL 0)
        message(FATAL_ERROR "External installed-package consumer execution failed with exit code ${_consumer_test_result}.")
    endif()
endif()
