if(NOT DEFINED CMAKE_COMMAND OR NOT DEFINED BUILD_DIRECTORY OR
   NOT DEFINED TEST_SOURCE_DIRECTORY OR NOT DEFINED TEST_BINARY_DIRECTORY OR
   NOT DEFINED INSTALL_PREFIX)
    message(FATAL_ERROR "Missing required install-consumer test arguments")
endif()
file(REMOVE_RECURSE "${TEST_BINARY_DIRECTORY}" "${INSTALL_PREFIX}")
file(MAKE_DIRECTORY "${TEST_BINARY_DIRECTORY}" "${INSTALL_PREFIX}")
set(_install_command "${CMAKE_COMMAND}" --install "${BUILD_DIRECTORY}" --prefix "${INSTALL_PREFIX}")
if(DEFINED CONFIGURATION AND NOT CONFIGURATION STREQUAL "")
    list(APPEND _install_command --config "${CONFIGURATION}")
endif()
execute_process(COMMAND ${_install_command}
    RESULT_VARIABLE _install_result OUTPUT_VARIABLE _install_out ERROR_VARIABLE _install_err)
if(NOT _install_result EQUAL 0)
    message(FATAL_ERROR "GPlatform install failed (${_install_result}).\n${_install_out}\n${_install_err}")
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" -S "${TEST_SOURCE_DIRECTORY}" -B "${TEST_BINARY_DIRECTORY}/build"
        "-DCMAKE_PREFIX_PATH=${INSTALL_PREFIX}"
    RESULT_VARIABLE _configure_result OUTPUT_VARIABLE _configure_out ERROR_VARIABLE _configure_err)
if(NOT _configure_result EQUAL 0)
    message(FATAL_ERROR "External SDK consumer configure failed (${_configure_result}).\n${_configure_out}\n${_configure_err}")
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" --build "${TEST_BINARY_DIRECTORY}/build" --config "${CONFIGURATION}"
    RESULT_VARIABLE _build_result OUTPUT_VARIABLE _build_out ERROR_VARIABLE _build_err)
if(NOT _build_result EQUAL 0)
    message(FATAL_ERROR "External SDK consumer build failed (${_build_result}).\n${_build_out}\n${_build_err}")
endif()
file(GLOB_RECURSE _consumer_candidates
    "${TEST_BINARY_DIRECTORY}/build/gplatform_foundation_sdk_external_consumer*"
    "${TEST_BINARY_DIRECTORY}/build/*/gplatform_foundation_sdk_external_consumer.exe")
set(_consumer_exe "")
foreach(_candidate IN LISTS _consumer_candidates)
    if(NOT IS_DIRECTORY "${_candidate}" AND _candidate MATCHES "gplatform_foundation_sdk_external_consumer(\\.exe)?$")
        set(_consumer_exe "${_candidate}")
        break()
    endif()
endforeach()
if(_consumer_exe STREQUAL "")
    message(FATAL_ERROR "External consumer executable was not produced")
endif()
execute_process(COMMAND "${_consumer_exe}" RESULT_VARIABLE _run_result)
if(NOT _run_result EQUAL 0)
    message(FATAL_ERROR "External SDK consumer exited with code ${_run_result}")
endif()
