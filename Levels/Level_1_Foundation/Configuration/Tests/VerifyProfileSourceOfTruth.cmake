cmake_minimum_required(VERSION 3.20)

# Enforce one canonical owner for the four legacy runtime-profile migration
# fixtures. Android exporter/device profiles are a separate Level 2 domain.
if(NOT DEFINED PROFILE_DIRECTORY OR NOT DEFINED REPOSITORY_ROOT OR NOT DEFINED BINARY_ROOT)
    message(FATAL_ERROR "PROFILE_DIRECTORY, REPOSITORY_ROOT and BINARY_ROOT are required")
endif()

file(REAL_PATH "${REPOSITORY_ROOT}" _repository_root)
file(REAL_PATH "${BINARY_ROOT}" _binary_root)
file(REAL_PATH "${PROFILE_DIRECTORY}" _profile_directory)
set(_canonical_profile_directory
    "${_repository_root}/Levels/Level_1_Foundation/Configuration/Profiles")
file(REAL_PATH "${_canonical_profile_directory}" _canonical_profile_directory)

if(NOT _profile_directory STREQUAL _canonical_profile_directory)
    message(FATAL_ERROR
        "Runtime compatibility profiles must be read only from Level 1: ${_canonical_profile_directory}")
endif()

if(EXISTS "${_repository_root}/Config")
    message(FATAL_ERROR
        "The repository-root Config directory is forbidden; profile fixtures belong to Level 1")
endif()

set(_profiles Development Editor Player Production)

# A profile file with one of the canonical runtime names may exist only in the
# Level 1 owner directory. This deliberately does not match Android JSON
# emulator/profiler profiles, which are independently owned by Level 2.
foreach(_profile IN LISTS _profiles)
    file(GLOB_RECURSE _candidates LIST_DIRECTORIES FALSE
        "${_repository_root}/${_profile}.cfg"
        "${_repository_root}/*/${_profile}.cfg")
    foreach(_candidate IN LISTS _candidates)
        file(REAL_PATH "${_candidate}" _candidate_real)
        cmake_path(IS_PREFIX _binary_root "${_candidate_real}" NORMALIZE _candidate_is_generated)
        if(_candidate_is_generated)
            continue()
        endif()
        if(NOT _candidate_real STREQUAL "${_profile_directory}/${_profile}.cfg")
            message(FATAL_ERROR
                "Duplicate runtime profile '${_profile}.cfg' outside Level 1: ${_candidate_real}")
        endif()
    endforeach()
endforeach()

# Reject source-code consumers that hard-code any path below a Config directory.
file(GLOB_RECURSE _source_files LIST_DIRECTORIES FALSE
    "${_repository_root}/*.cpp"
    "${_repository_root}/*.cc"
    "${_repository_root}/*.cxx"
    "${_repository_root}/*.h"
    "${_repository_root}/*.hpp"
    "${_repository_root}/*.cmake"
    "${_repository_root}/*.py"
    "${_repository_root}/*.ps1"
    "${_repository_root}/*.bat"
    "${_repository_root}/*.cmd"
    "${_repository_root}/*.sh"
    "${_repository_root}/*.json"
    "${_repository_root}/*.xml"
    "${_repository_root}/*.cs"
    "${_repository_root}/*.js"
    "${_repository_root}/*.ts"
    "${_repository_root}/*.java"
    "${_repository_root}/*.yml"
    "${_repository_root}/*.yaml"
    "${_repository_root}/*.txt"
    "${_repository_root}/*.in"
    "${_repository_root}/*.gradle"
    "${_repository_root}/*.kts"
    "${_repository_root}/CMakeLists.txt")
foreach(_source_file IN LISTS _source_files)
    if(_source_file STREQUAL CMAKE_CURRENT_LIST_FILE OR
       _source_file MATCHES "/\\.github/workflows/manual-windows-build\\.yml$" OR
       _source_file MATCHES "/\\.github/workflows/manual-gplatform-runtime-build\\.yml$")
        # Windows packaging workflows deliberately stage canonical Level 1
        # profile files under the portable artifact's Config/Profiles layout.
        # These are package-internal runtime paths, not repository source
        # consumers of a retired configuration directory.
        continue()
    endif()
    file(REAL_PATH "${_source_file}" _source_file_real)
    cmake_path(IS_PREFIX _binary_root "${_source_file_real}" NORMALIZE _source_is_generated)
    if(_source_is_generated)
        continue()
    endif()
    file(STRINGS "${_source_file}" _legacy_path_references
        REGEX "Config[/\\\\]|[\\\"']Config[\\\"']")
    if(_legacy_path_references)
        message(FATAL_ERROR
            "A source consumer still references a Config directory path in ${_source_file}: ${_legacy_path_references}")
    endif()
endforeach()

foreach(_profile IN LISTS _profiles)
    set(_path "${_profile_directory}/${_profile}.cfg")
    if(NOT EXISTS "${_path}")
        message(FATAL_ERROR "Canonical profile is missing: ${_path}")
    endif()

    file(STRINGS "${_path}" _lines)
    set(_seen_keys)
    foreach(_line IN LISTS _lines)
        string(STRIP "${_line}" _line)
        if(_line STREQUAL "" OR _line MATCHES "^[#;]")
            continue()
        endif()
        if(NOT _line MATCHES "^([^=]+)=(.*)$")
            message(FATAL_ERROR "Malformed profile entry in ${_path}: ${_line}")
        endif()
        string(STRIP "${CMAKE_MATCH_1}" _key)
        if(_key IN_LIST _seen_keys)
            message(FATAL_ERROR "Duplicate key '${_key}' in ${_path}")
        endif()
        list(APPEND _seen_keys "${_key}")
    endforeach()

    if(NOT "runtime.profile" IN_LIST _seen_keys)
        message(FATAL_ERROR "Profile identity is missing from ${_path}")
    endif()

    if(_profile STREQUAL "Player")
        set(_expected_keys runtime.profile renderer.vsync)
    else()
        set(_expected_keys runtime.profile renderer.vsync editor.auto_save
            editor.auto_save_interval_seconds jobs.worker_count memory.frame_arena_bytes)
    endif()
    list(LENGTH _seen_keys _actual_key_count)
    list(LENGTH _expected_keys _expected_key_count)
    if(NOT _actual_key_count EQUAL _expected_key_count)
        message(FATAL_ERROR
            "${_profile} has ${_actual_key_count} keys; expected exactly ${_expected_key_count}")
    endif()
    foreach(_key IN LISTS _seen_keys)
        if(NOT _key IN_LIST _expected_keys)
            message(FATAL_ERROR "Unexpected key '${_key}' in ${_path}")
        endif()
    endforeach()
endforeach()

function(require_profile_value profile key expected)
    file(STRINGS "${_profile_directory}/${profile}.cfg" _lines)
    set(_matches 0)
    foreach(_line IN LISTS _lines)
        string(STRIP "${_line}" _line)
        if(_line MATCHES "^([^=]+)=(.*)$")
            string(STRIP "${CMAKE_MATCH_1}" _key)
            string(STRIP "${CMAKE_MATCH_2}" _value)
            if(_key STREQUAL "${key}")
                math(EXPR _matches "${_matches} + 1")
                if(NOT _value STREQUAL "${expected}")
                    message(FATAL_ERROR
                        "${profile}.${key}: expected '${expected}', got '${_value}'")
                endif()
            endif()
        endif()
    endforeach()
    if(NOT _matches EQUAL 1)
        message(FATAL_ERROR "${profile}.${key} must occur exactly once")
    endif()
endfunction()

require_profile_value(Development runtime.profile Development)
require_profile_value(Development renderer.vsync false)
require_profile_value(Development editor.auto_save true)
require_profile_value(Development editor.auto_save_interval_seconds 30)
require_profile_value(Development jobs.worker_count 0)
require_profile_value(Development memory.frame_arena_bytes 2097152)
require_profile_value(Editor runtime.profile Editor)
require_profile_value(Editor renderer.vsync true)
require_profile_value(Editor editor.auto_save true)
require_profile_value(Editor editor.auto_save_interval_seconds 120)
require_profile_value(Editor jobs.worker_count 0)
require_profile_value(Editor memory.frame_arena_bytes 1048576)
require_profile_value(Player runtime.profile Player)
require_profile_value(Player renderer.vsync true)
require_profile_value(Production runtime.profile Production)
require_profile_value(Production renderer.vsync true)
require_profile_value(Production editor.auto_save false)
require_profile_value(Production editor.auto_save_interval_seconds 120)
require_profile_value(Production jobs.worker_count 0)
require_profile_value(Production memory.frame_arena_bytes 1048576)

message(STATUS "Canonical Level 1 runtime-profile fixtures and ownership verified")
