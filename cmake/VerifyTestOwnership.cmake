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
    file(STRINGS "${_cmake_file}" _legacy_test_references REGEX "tests/Core/")
    if(_legacy_test_references)
        message(FATAL_ERROR
            "Build script references retired root tests/Core in ${_cmake_file}: ${_legacy_test_references}")
    endif()
endforeach()

# CMake rejects duplicate concrete target definitions at configure time. This
# source-level guard additionally catches duplicate declarations before target
# generation and reports the owning build files.
set(_target_owners)
foreach(_cmake_file IN LISTS _cmake_files)
    file(READ "${_cmake_file}" _cmake_text)
    string(REGEX MATCHALL
        "add_(executable|library)[ \t\r\n]*\\([ \t\r\n]*[A-Za-z0-9_.:+-]+"
        _target_declarations "${_cmake_text}")
    foreach(_declaration IN LISTS _target_declarations)
        string(REGEX REPLACE
            "^add_(executable|library)[ \t\r\n]*\\([ \t\r\n]*" ""
            _target_name "${_declaration}")
        string(STRIP "${_target_name}" _target_name)
        if(_target_name IN_LIST _seen_targets)
            message(FATAL_ERROR
                "Duplicate CMake target '${_target_name}' found while scanning ${_cmake_file}; prior owners: ${_target_owners}")
        endif()
        list(APPEND _seen_targets "${_target_name}")
        list(APPEND _target_owners "${_cmake_file}:${_target_name}")
    endforeach()
endforeach()

message(STATUS "Test ownership layout and unique CMake target declarations verified")
