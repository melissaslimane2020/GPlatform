if(NOT DEFINED ENGINE_BINARY_DIR OR NOT DEFINED ENGINE_SOURCE_DIR OR
   NOT DEFINED ENGINE_TEST_BINARY_DIR OR NOT DEFINED ENGINE_INSTALL_PREFIX OR
   NOT DEFINED ENGINE_GENERATOR)
    message(FATAL_ERROR "Engine installed-consumer test is missing required paths or generator")
endif()

file(REMOVE_RECURSE "${ENGINE_TEST_BINARY_DIR}" "${ENGINE_INSTALL_PREFIX}")
file(MAKE_DIRECTORY "${ENGINE_TEST_BINARY_DIR}" "${ENGINE_INSTALL_PREFIX}")

set(_install_command "${CMAKE_COMMAND}" --install "${ENGINE_BINARY_DIR}" --prefix "${ENGINE_INSTALL_PREFIX}")
if(DEFINED ENGINE_CONFIG AND NOT ENGINE_CONFIG STREQUAL "")
    list(APPEND _install_command --config "${ENGINE_CONFIG}")
endif()
execute_process(COMMAND ${_install_command}
    RESULT_VARIABLE _install_result OUTPUT_VARIABLE _install_out ERROR_VARIABLE _install_err)
if(NOT _install_result EQUAL 0)
    message(FATAL_ERROR "Installing the Engine package and its exported dependencies failed (${_install_result}).\n${_install_out}\n${_install_err}")
endif()

set(_configure_command "${CMAKE_COMMAND}"
    -S "${ENGINE_SOURCE_DIR}/tests/Packaging/ConsumerSmoke"
    -B "${ENGINE_TEST_BINARY_DIR}/consumer-build"
    -G "${ENGINE_GENERATOR}"
    "-DCMAKE_PREFIX_PATH=${ENGINE_INSTALL_PREFIX}")
if(DEFINED ENGINE_GENERATOR_PLATFORM AND NOT ENGINE_GENERATOR_PLATFORM STREQUAL "")
    list(APPEND _configure_command -A "${ENGINE_GENERATOR_PLATFORM}")
endif()
if(DEFINED ENGINE_GENERATOR_TOOLSET AND NOT ENGINE_GENERATOR_TOOLSET STREQUAL "")
    list(APPEND _configure_command -T "${ENGINE_GENERATOR_TOOLSET}")
endif()
if(DEFINED ENGINE_TOOLCHAIN_FILE AND NOT ENGINE_TOOLCHAIN_FILE STREQUAL "")
    list(APPEND _configure_command "-DCMAKE_TOOLCHAIN_FILE=${ENGINE_TOOLCHAIN_FILE}")
endif()
execute_process(COMMAND ${_configure_command}
    RESULT_VARIABLE _configure_result OUTPUT_VARIABLE _configure_out ERROR_VARIABLE _configure_err)
if(NOT _configure_result EQUAL 0)
    message(FATAL_ERROR "External installed Engine consumer configure failed (${_configure_result}).\n${_configure_out}\n${_configure_err}")
endif()

set(_build_command "${CMAKE_COMMAND}" --build "${ENGINE_TEST_BINARY_DIR}/consumer-build")
if(DEFINED ENGINE_CONFIG AND NOT ENGINE_CONFIG STREQUAL "")
    list(APPEND _build_command --config "${ENGINE_CONFIG}")
endif()
execute_process(COMMAND ${_build_command}
    RESULT_VARIABLE _build_result OUTPUT_VARIABLE _build_out ERROR_VARIABLE _build_err)
if(NOT _build_result EQUAL 0)
    message(FATAL_ERROR "External installed Engine consumer build failed (${_build_result}).\n${_build_out}\n${_build_err}")
endif()

find_program(_engine_ctest NAMES ctest REQUIRED)
set(_test_command "${_engine_ctest}" --test-dir "${ENGINE_TEST_BINARY_DIR}/consumer-build" --output-on-failure)
if(DEFINED ENGINE_CONFIG AND NOT ENGINE_CONFIG STREQUAL "")
    list(APPEND _test_command -C "${ENGINE_CONFIG}")
endif()
execute_process(COMMAND ${_test_command}
    RESULT_VARIABLE _test_result OUTPUT_VARIABLE _test_out ERROR_VARIABLE _test_err)
if(NOT _test_result EQUAL 0)
    message(FATAL_ERROR "External installed Engine consumer execution failed (${_test_result}).\n${_test_out}\n${_test_err}")
endif()
