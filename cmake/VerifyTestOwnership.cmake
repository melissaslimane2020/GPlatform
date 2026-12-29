cmake_minimum_required(VERSION 3.20)

if(NOT DEFINED GPLATFORM_SOURCE_ROOT)
    message(FATAL_ERROR "GPLATFORM_SOURCE_ROOT is required")
endif()
file(REAL_PATH "${GPLATFORM_SOURCE_ROOT}" _root)

# System tests are owned by their Level/module. The former repository-wide
# tests/Core directory is not an allowed home for system behavior tests.
file(GLOB_RECURSE _root_core_tests LIST_DIRECTORIES FALSE
    "${_root}/tests/Core/*.cpp"
    "${_root}/tests/Core/*.cc"
    "${_root}/tests/Core/*.cxx")
if(_root_core_tests)
    message(FATAL_ERROR "System tests remain in repository-root tests/Core: ${_root_core_tests}")
endif()

# No build script may continue compiling from the retired root test directory.
file(GLOB_RECURSE _cmake_files LIST_DIRECTORIES FALSE
    "${_root}/CMakeLists.txt"
    "${_root}/*/CMakeLists.txt"
    "${_root}/*.cmake"
    "${_root}/cmake/*.cmake")
list(REMOVE_DUPLICATES _cmake_files)
foreach(_cmake_file IN LISTS _cmake_files)
    if(_cmake_file STREQUAL CMAKE_CURRENT_LIST_FILE OR
       _cmake_file MATCHES "/Verify[^/]*\\.cmake$")
        # Verifier scripts intentionally contain retired-path tokens as
        # regression assertions; they are not product build references.
        continue()
    endif()
    file(READ "${_cmake_file}" _cmake_text)
    set(_project_root_tests "\${PROJECT_SOURCE_DIR}/tests/Core/")
    set(_cmake_root_tests "\${CMAKE_SOURCE_DIR}/tests/Core/")
    string(FIND "${_cmake_text}" "${_project_root_tests}" _project_root_test_reference)
    string(FIND "${_cmake_text}" "${_cmake_root_tests}" _cmake_root_test_reference)
    if(NOT _project_root_test_reference EQUAL -1 OR NOT _cmake_root_test_reference EQUAL -1)
        message(FATAL_ERROR
            "Build script references retired repository-root tests/Core in ${_cmake_file}")
    endif()
endforeach()

# A source implementation must be compiled by one root test target only.
# Shared implementation files belong in a support library linked by consumers.
file(READ "${_root}/CMakeLists.txt" _root_cmake)
string(REGEX MATCHALL "[A-Za-z0-9_./-]+\\.cpp" _root_cpp_sources "${_root_cmake}")
set(_seen_root_cpp_sources)
foreach(_source IN LISTS _root_cpp_sources)
    if(_source IN_LIST _seen_root_cpp_sources)
        message(FATAL_ERROR
            "Duplicate C++ source registration in root CMakeLists.txt: ${_source}. Compile it once in an owning support target.")
    endif()
    list(APPEND _seen_root_cpp_sources "${_source}")
endforeach()

message(STATUS "Test ownership layout and unique root C++ source registration verified")
