if(NOT DEFINED GPLATFORM_AUDIO_SOURCE_DIR
        OR NOT DEFINED GPLATFORM_AUDIO_POLICY_TEST_BINARY_DIR)
    message(FATAL_ERROR "miniaudio dependency policy test requires source and binary directories.")
endif()

set(_probe_root "${GPLATFORM_AUDIO_POLICY_TEST_BINARY_DIR}")
file(REMOVE_RECURSE "${_probe_root}")
file(MAKE_DIRECTORY "${_probe_root}")

# Case 1: a manually supplied header directory outside the pinned vcpkg
# triplet include root must be rejected before any target is created.
set(_wrong_path_root "${_probe_root}/wrong-path")
set(_wrong_path_installed "${_wrong_path_root}/vcpkg_installed")
set(_wrong_path_include "${_wrong_path_root}/developer-include")
file(MAKE_DIRECTORY "${_wrong_path_installed}/x64-test/include" "${_wrong_path_include}")
set(_probe_cmake [=[
cmake_minimum_required(VERSION 3.25)
project(GPlatformMiniaudioPolicyProbe LANGUAGES CXX)
set(VCPKG_INSTALLED_DIR "@INSTALLED@")
set(VCPKG_TARGET_TRIPLET "x64-test")
set(GPLATFORM_MINIAUDIO_INCLUDE_DIR "@UNTRUSTED@" CACHE PATH "" FORCE)
add_subdirectory("@ENGINE@" "${CMAKE_CURRENT_BINARY_DIR}/engine")
]=])
string(REPLACE "@INSTALLED@" "${_wrong_path_installed}" _probe_cmake "${_probe_cmake}")
string(REPLACE "@UNTRUSTED@" "${_wrong_path_include}" _probe_cmake "${_probe_cmake}")
string(REPLACE "@ENGINE@" "${GPLATFORM_AUDIO_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine" _probe_cmake "${_probe_cmake}")
file(WRITE "${_wrong_path_root}/CMakeLists.txt" "${_probe_cmake}")
execute_process(
    COMMAND "${CMAKE_COMMAND}" -S "${_wrong_path_root}" -B "${_wrong_path_root}/build"
    RESULT_VARIABLE _wrong_path_result
    OUTPUT_VARIABLE _wrong_path_stdout
    ERROR_VARIABLE _wrong_path_stderr)
if(_wrong_path_result EQUAL 0)
    message(FATAL_ERROR "CMake accepted an untrusted developer-local miniaudio include directory.")
endif()
set(_wrong_path_output "${_wrong_path_stdout}${_wrong_path_stderr}")
string(FIND "${_wrong_path_output}" "arbitrary local headers are not accepted" _wrong_path_message_index)
if(_wrong_path_message_index EQUAL -1)
    message(FATAL_ERROR "The untrusted-header probe failed for an unexpected reason:
${_wrong_path_output}")
endif()

# Case 2: even a header placed under a vcpkg-shaped directory must fail when
# its MA_VERSION macros do not match the approved 0.11.26 pin.
set(_wrong_version_root "${_probe_root}/wrong-version")
set(_wrong_version_installed "${_wrong_version_root}/vcpkg_installed")
set(_wrong_version_include "${_wrong_version_installed}/x64-test/include")
file(MAKE_DIRECTORY "${_wrong_version_include}")
file(WRITE "${_wrong_version_include}/miniaudio.h"
    "#define MA_VERSION_MAJOR 0
#define MA_VERSION_MINOR 11
#define MA_VERSION_REVISION 25
")
set(_probe_cmake [=[
cmake_minimum_required(VERSION 3.25)
project(GPlatformMiniaudioPolicyProbe LANGUAGES CXX)
set(VCPKG_INSTALLED_DIR "@INSTALLED@")
set(VCPKG_TARGET_TRIPLET "x64-test")
add_subdirectory("@ENGINE@" "${CMAKE_CURRENT_BINARY_DIR}/engine")
]=])
string(REPLACE "@INSTALLED@" "${_wrong_version_installed}" _probe_cmake "${_probe_cmake}")
string(REPLACE "@ENGINE@" "${GPLATFORM_AUDIO_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine" _probe_cmake "${_probe_cmake}")
file(WRITE "${_wrong_version_root}/CMakeLists.txt" "${_probe_cmake}")
execute_process(
    COMMAND "${CMAKE_COMMAND}" -S "${_wrong_version_root}" -B "${_wrong_version_root}/build"
    RESULT_VARIABLE _wrong_version_result
    OUTPUT_VARIABLE _wrong_version_stdout
    ERROR_VARIABLE _wrong_version_stderr)
if(_wrong_version_result EQUAL 0)
    message(FATAL_ERROR "CMake accepted miniaudio 0.11.25 instead of the approved 0.11.26.")
endif()
set(_wrong_version_output "${_wrong_version_stdout}${_wrong_version_stderr}")
string(FIND "${_wrong_version_output}" "GPlatform requires miniaudio 0.11.26" _wrong_version_message_index)
if(_wrong_version_message_index EQUAL -1)
    message(FATAL_ERROR "The wrong-version probe failed for an unexpected reason:
${_wrong_version_output}")
endif()

message(STATUS "miniaudio dependency policy rejects untrusted header paths and mismatched versions.")
