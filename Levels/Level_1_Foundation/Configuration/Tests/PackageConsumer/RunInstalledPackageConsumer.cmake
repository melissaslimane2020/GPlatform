if(NOT DEFINED GPLATFORM_BINARY_DIR OR NOT DEFINED GPLATFORM_SOURCE_DIR OR NOT DEFINED GPLATFORM_TEST_PREFIX)
    message(FATAL_ERROR "Package consumer test is missing required paths")
endif()

file(REMOVE_RECURSE "${GPLATFORM_TEST_PREFIX}")
execute_process(
    COMMAND "${CMAKE_COMMAND}" --install "${GPLATFORM_BINARY_DIR}" --prefix "${GPLATFORM_TEST_PREFIX}"
    RESULT_VARIABLE install_result
)
if(NOT install_result EQUAL 0)
    message(FATAL_ERROR "Installing GPlatformConfiguration for the clean consumer failed")
endif()

set(consumer_source "${GPLATFORM_SOURCE_DIR}/Tests/PackageConsumer")
set(consumer_binary "${GPLATFORM_TEST_PREFIX}/consumer-build")
set(common_args
    -S "${consumer_source}"
    -B "${consumer_binary}"
    "-DCMAKE_PREFIX_PATH=${GPLATFORM_TEST_PREFIX}"
    "-DGPLATFORM_REQUESTED_VERSION=1.0.0"
    "-DGPLATFORM_REQUIRE_EXACT=ON"
)
if(DEFINED GPLATFORM_GENERATOR AND NOT GPLATFORM_GENERATOR STREQUAL "")
    list(APPEND common_args -G "${GPLATFORM_GENERATOR}")
endif()
if(DEFINED GPLATFORM_TOOLCHAIN_FILE AND NOT GPLATFORM_TOOLCHAIN_FILE STREQUAL "")
    list(APPEND common_args "-DCMAKE_TOOLCHAIN_FILE=${GPLATFORM_TOOLCHAIN_FILE}")
endif()
if(DEFINED GPLATFORM_ANDROID_ABI AND NOT GPLATFORM_ANDROID_ABI STREQUAL "")
    list(APPEND common_args "-DANDROID_ABI=${GPLATFORM_ANDROID_ABI}")
endif()
if(DEFINED GPLATFORM_ANDROID_PLATFORM AND NOT GPLATFORM_ANDROID_PLATFORM STREQUAL "")
    list(APPEND common_args "-DANDROID_PLATFORM=${GPLATFORM_ANDROID_PLATFORM}")
endif()

execute_process(COMMAND "${CMAKE_COMMAND}" ${common_args} RESULT_VARIABLE configure_result)
if(NOT configure_result EQUAL 0)
    message(FATAL_ERROR "Clean consumer configuration failed to resolve the installed package dependency graph")
endif()

set(build_args --build "${consumer_binary}")
if(DEFINED GPLATFORM_CONFIG AND NOT GPLATFORM_CONFIG STREQUAL "")
    list(APPEND build_args --config "${GPLATFORM_CONFIG}")
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" ${build_args} RESULT_VARIABLE build_result)
if(NOT build_result EQUAL 0)
    message(FATAL_ERROR "Clean consumer build failed")
endif()

# A different major must not be accepted as compatible with the installed 1.x package.
set(incompatible_binary "${GPLATFORM_TEST_PREFIX}/incompatible-major-build")
execute_process(
    COMMAND "${CMAKE_COMMAND}" -S "${consumer_source}" -B "${incompatible_binary}"
        "-DCMAKE_PREFIX_PATH=${GPLATFORM_TEST_PREFIX}"
        "-DGPLATFORM_REQUESTED_VERSION=2.0.0"
        "-DGPLATFORM_REQUIRE_EXACT=OFF"
    RESULT_VARIABLE incompatible_result
    OUTPUT_QUIET ERROR_QUIET
)
if(incompatible_result EQUAL 0)
    message(FATAL_ERROR "Installed package incorrectly accepted a different major version")
endif()
