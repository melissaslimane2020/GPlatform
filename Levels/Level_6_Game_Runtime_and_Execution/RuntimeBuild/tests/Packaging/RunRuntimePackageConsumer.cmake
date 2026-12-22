if(NOT DEFINED GP_SOURCE_DIR OR NOT DEFINED GP_BINARY_DIR OR NOT DEFINED GP_TEST_SOURCE_DIR OR NOT DEFINED GP_GENERATOR)
    message(FATAL_ERROR "Runtime package consumer test is missing required CMake arguments.")
endif()

set(_test_root "${GP_BINARY_DIR}/runtime-package-consumer")
set(_prefix "${_test_root}/install")
set(_consumer_build "${_test_root}/consumer-build")
file(REMOVE_RECURSE "${_test_root}")
file(MAKE_DIRECTORY "${_test_root}")

set(_install_command "${CMAKE_COMMAND}" --install "${GP_BINARY_DIR}" --prefix "${_prefix}")
if(DEFINED GP_CONFIG AND NOT GP_CONFIG STREQUAL "")
    list(APPEND _install_command --config "${GP_CONFIG}")
endif()
execute_process(COMMAND ${_install_command}
    RESULT_VARIABLE _install_result
    OUTPUT_VARIABLE _install_output
    ERROR_VARIABLE _install_error)
if(NOT _install_result EQUAL 0)
    message(FATAL_ERROR "GPlatform Runtime install failed (${_install_result}).\n${_install_output}\n${_install_error}")
endif()

set(_configure_command "${CMAKE_COMMAND}" -S "${GP_TEST_SOURCE_DIR}" -B "${_consumer_build}" -G "${GP_GENERATOR}")
if(DEFINED GP_GENERATOR_PLATFORM AND NOT GP_GENERATOR_PLATFORM STREQUAL "")
    list(APPEND _configure_command -A "${GP_GENERATOR_PLATFORM}")
endif()
if(DEFINED GP_GENERATOR_TOOLSET AND NOT GP_GENERATOR_TOOLSET STREQUAL "")
    list(APPEND _configure_command -T "${GP_GENERATOR_TOOLSET}")
endif()
if(DEFINED GP_TOOLCHAIN_FILE AND NOT GP_TOOLCHAIN_FILE STREQUAL "")
    list(APPEND _configure_command "-DCMAKE_TOOLCHAIN_FILE=${GP_TOOLCHAIN_FILE}")
endif()
if(DEFINED GP_BUILD_TYPE AND NOT GP_BUILD_TYPE STREQUAL "")
    list(APPEND _configure_command "-DCMAKE_BUILD_TYPE=${GP_BUILD_TYPE}")
endif()
if(DEFINED GP_VCPKG_TARGET_TRIPLET AND NOT GP_VCPKG_TARGET_TRIPLET STREQUAL "")
    list(APPEND _configure_command "-DVCPKG_TARGET_TRIPLET=${GP_VCPKG_TARGET_TRIPLET}")
endif()
if((DEFINED GP_VCPKG_TARGET_TRIPLET AND NOT GP_VCPKG_TARGET_TRIPLET STREQUAL "") OR GP_TOOLCHAIN_FILE MATCHES "vcpkg")
    list(APPEND _configure_command "-DVCPKG_MANIFEST_DIR=${GP_SOURCE_DIR}")
endif()
set(_combined_prefix "${_prefix}")
if(DEFINED GP_PREFIX_PATH AND NOT GP_PREFIX_PATH STREQUAL "")
    string(REPLACE "\\;" ";" _parent_prefix_path "${GP_PREFIX_PATH}")
    list(APPEND _combined_prefix "${_parent_prefix_path}")
endif()
string(REPLACE ";" "\\;" _escaped_prefix_path "${_combined_prefix}")
list(APPEND _configure_command "-DCMAKE_PREFIX_PATH=${_escaped_prefix_path}")
execute_process(COMMAND ${_configure_command}
    RESULT_VARIABLE _configure_result
    OUTPUT_VARIABLE _configure_output
    ERROR_VARIABLE _configure_error)
if(NOT _configure_result EQUAL 0)
    message(FATAL_ERROR "Installed Runtime consumer configure failed (${_configure_result}).\n${_configure_output}\n${_configure_error}")
endif()

set(_build_command "${CMAKE_COMMAND}" --build "${_consumer_build}" --parallel 2)
if(DEFINED GP_CONFIG AND NOT GP_CONFIG STREQUAL "")
    list(APPEND _build_command --config "${GP_CONFIG}")
endif()
execute_process(COMMAND ${_build_command}
    RESULT_VARIABLE _build_result
    OUTPUT_VARIABLE _build_output
    ERROR_VARIABLE _build_error)
if(NOT _build_result EQUAL 0)
    message(FATAL_ERROR "Installed Runtime consumer build failed (${_build_result}).\n${_build_output}\n${_build_error}")
endif()
message(STATUS "GPlatform Runtime installed consumer configured and built successfully.")
