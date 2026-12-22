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

execute_process(
    COMMAND "${CMAKE_COMMAND}"
        -S "${GPLATFORM_AUDIO_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/CMakeTests/InstallConsumer"
        -B "${_consumer_build}"
        "-DCMAKE_PREFIX_PATH=${_prefix}"
    RESULT_VARIABLE _configure_result
)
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
