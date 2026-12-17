if(NOT DEFINED GPLATFORM_BINARY_DIR OR NOT DEFINED GPLATFORM_TEST_BINARY_DIR OR
   NOT DEFINED GPLATFORM_SOURCE_DIR OR NOT DEFINED GPLATFORM_GENERATOR)
    message(FATAL_ERROR "Missing package consumer test configuration")
endif()

set(_install_prefix "${GPLATFORM_TEST_BINARY_DIR}/install")
set(_consumer_build "${GPLATFORM_TEST_BINARY_DIR}/consumer-build")
file(REMOVE_RECURSE "${GPLATFORM_TEST_BINARY_DIR}")

set(_install_command
    "${CMAKE_COMMAND}" --install "${GPLATFORM_BINARY_DIR}"
    --prefix "${_install_prefix}" --component EngineMemory
)
if(NOT GPLATFORM_CONFIG STREQUAL "")
    list(APPEND _install_command --config "${GPLATFORM_CONFIG}")
endif()
execute_process(COMMAND ${_install_command} RESULT_VARIABLE _install_result)
if(NOT _install_result EQUAL 0)
    message(FATAL_ERROR "EngineMemory component installation failed: ${_install_result}")
endif()
if(EXISTS "${_install_prefix}/include/GPlatform/Scene/WorldResourceOwnership.hpp")
    message(FATAL_ERROR "Scene lifecycle integration leaked into the standalone EngineMemory package")
endif()

set(_configure_command
    "${CMAKE_COMMAND}" -S
    "${GPLATFORM_SOURCE_DIR}/Levels/Level_1_Foundation/MemoryResources/Tests/PackageInstall/consumer"
    -B "${_consumer_build}" -G "${GPLATFORM_GENERATOR}"
    "-DCMAKE_PREFIX_PATH=${_install_prefix}"
)
if(DEFINED GPLATFORM_GENERATOR_PLATFORM AND NOT GPLATFORM_GENERATOR_PLATFORM STREQUAL "")
    list(APPEND _configure_command -A "${GPLATFORM_GENERATOR_PLATFORM}")
endif()
if(DEFINED GPLATFORM_GENERATOR_TOOLSET AND NOT GPLATFORM_GENERATOR_TOOLSET STREQUAL "")
    list(APPEND _configure_command -T "${GPLATFORM_GENERATOR_TOOLSET}")
endif()
execute_process(COMMAND ${_configure_command} RESULT_VARIABLE _configure_result)
if(NOT _configure_result EQUAL 0)
    message(FATAL_ERROR "External EngineMemory consumer configuration failed: ${_configure_result}")
endif()

if(GPLATFORM_CONFIG STREQUAL "")
    execute_process(COMMAND "${CMAKE_COMMAND}" --build "${_consumer_build}"
                    RESULT_VARIABLE _build_result)
else()
    execute_process(COMMAND "${CMAKE_COMMAND}" --build "${_consumer_build}"
                    --config "${GPLATFORM_CONFIG}" RESULT_VARIABLE _build_result)
endif()
if(NOT _build_result EQUAL 0)
    message(FATAL_ERROR "External EngineMemory consumer build failed: ${_build_result}")
endif()

find_program(GPLATFORM_CTEST_EXECUTABLE ctest)
if(NOT GPLATFORM_CTEST_EXECUTABLE)
    message(FATAL_ERROR "ctest executable was not found")
endif()
if(GPLATFORM_CONFIG STREQUAL "")
    execute_process(COMMAND "${GPLATFORM_CTEST_EXECUTABLE}" --test-dir "${_consumer_build}"
                    --output-on-failure RESULT_VARIABLE _test_result)
else()
    execute_process(COMMAND "${GPLATFORM_CTEST_EXECUTABLE}" --test-dir "${_consumer_build}"
                    -C "${GPLATFORM_CONFIG}" --output-on-failure RESULT_VARIABLE _test_result)
endif()
if(NOT _test_result EQUAL 0)
    message(FATAL_ERROR "External EngineMemory consumer test failed: ${_test_result}")
endif()
