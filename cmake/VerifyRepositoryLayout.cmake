cmake_minimum_required(VERSION 3.25)

if(NOT DEFINED REPOSITORY_ROOT OR REPOSITORY_ROOT STREQUAL "")
    message(FATAL_ERROR "REPOSITORY_ROOT must point to the GPlatform checkout.")
endif()
file(REAL_PATH "${REPOSITORY_ROOT}" _root)

# Explicit top-level directory allowlist. .git is repository metadata only;
# .github is automation metadata; cmake contains repository-level build checks
# and package-config templates; Levels is the sole product/system tree.
set(_allowed_root_directories ".git" ".github" "cmake" "Levels")
file(GLOB _root_children LIST_DIRECTORIES TRUE "${_root}/*" "${_root}/.*")
foreach(_child IN LISTS _root_children)
    if(IS_DIRECTORY "${_child}")
        get_filename_component(_name "${_child}" NAME)
        if(NOT _name IN_LIST _allowed_root_directories)
            message(FATAL_ERROR "Unapproved repository-root directory: ${_name}/")
        endif()
    endif()
endforeach()

# Exact file allowlist. New root files require an explicit architectural
# decision and a corresponding update to this list and its documentation.
set(_allowed_root_files
    ".gitattributes"
    ".gitignore"
    "ARCHITECTURE_BASELINE_2026-12-21.md"
    "CMakeLists.txt"
    "FBI.MD"
    "REPOSITORY_ROOT_ALLOWLIST.md"
    "README.md"
    "real.md"
    "vcpkg-configuration.json"
    "vcpkg.json"
    ".github/workflows/android-platform-readiness.yml"
    ".github/workflows/manual-windows-build.yml"
    "cmake/GPlatformRuntimeConfig.cmake.in"
    "cmake/VerifyDomainPublicInterfaceOwnership.cmake"
    "cmake/VerifyTestOwnership.cmake"
    "cmake/VerifyRepositoryLayout.cmake"
)

file(GLOB_RECURSE _repository_files LIST_DIRECTORIES FALSE "${_root}/*" "${_root}/.*")
set(_unexpected_files)
foreach(_file IN LISTS _repository_files)
    file(RELATIVE_PATH _relative "${_root}" "${_file}")
    file(TO_CMAKE_PATH "${_relative}" _relative)
    if(_relative MATCHES "^\\.git/")
        continue()
    endif()
    if(_relative MATCHES "^Levels/")
        # Product code, tests, public interfaces, system documentation and
        # system-local build metadata must all live below a numbered owner.
        if(NOT _relative MATCHES "^Levels/Level_[0-9]+_[^/]+/" AND
           NOT _relative MATCHES "^Levels/[^/]+\\.md$")
            list(APPEND _unexpected_files "${_relative} (not under one numbered Level owner)")
        endif()
        continue()
    endif()
    if(NOT _relative IN_LIST _allowed_root_files)
        list(APPEND _unexpected_files "${_relative}")
    endif()
endforeach()

if(_unexpected_files)
    list(SORT _unexpected_files)
    string(JOIN "\n  - " _unexpected_report ${_unexpected_files})
    message(FATAL_ERROR
        "Files outside Levels/ violate the repository-root allowlist:\n  - ${_unexpected_report}")
endif()

# Explicitly forbid resurrection of retired product/source trees.
foreach(_retired_directory IN ITEMS "src" "include" "tests/Core" "Config")
    if(EXISTS "${_root}/${_retired_directory}")
        message(FATAL_ERROR "Retired repository-root path has reappeared: ${_retired_directory}/")
    endif()
endforeach()

# Reject stale build references to retired source/include/test/config roots.
# The verifier scripts themselves may name these paths to test their absence.
file(GLOB_RECURSE _build_metadata LIST_DIRECTORIES FALSE
    "${_root}/CMakeLists.txt" "${_root}/*/CMakeLists.txt" "${_root}/*.cmake")
foreach(_metadata IN LISTS _build_metadata)
    if(_metadata MATCHES "/Verify[^/]*\\.cmake$")
        continue()
    endif()
    file(READ "${_metadata}" _metadata_text)
    foreach(_forbidden IN ITEMS
        "add_subdirectory(src)"
        "src/CMakeLists.txt"
        "\${PROJECT_SOURCE_DIR}/include"
        "\${CMAKE_SOURCE_DIR}/include"
        "tests/Core/"
        "Config/Profiles/")
        string(FIND "${_metadata_text}" "${_forbidden}" _found)
        if(NOT _found EQUAL -1)
            file(RELATIVE_PATH _metadata_relative "${_root}" "${_metadata}")
            message(FATAL_ERROR
                "Build metadata ${_metadata_relative} still references retired path token: ${_forbidden}")
        endif()
    endforeach()
endforeach()

message(STATUS "GPlatform repository-root allowlist and single-Level placement verified.")
