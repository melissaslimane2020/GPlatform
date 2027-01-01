cmake_minimum_required(VERSION 3.25)

if(NOT DEFINED REPOSITORY_ROOT OR REPOSITORY_ROOT STREQUAL "")
    message(FATAL_ERROR "REPOSITORY_ROOT must point to the GPlatform checkout.")
endif()
file(REAL_PATH "${REPOSITORY_ROOT}" _root)
if(NOT IS_DIRECTORY "${_root}")
    message(FATAL_ERROR "REPOSITORY_ROOT is not an existing directory: ${_root}")
endif()

# Explicit top-level directory policy. ThirdPartyNotices is retained as the
# legal-notice owner for vendored dependencies; it is not a product source tree.
set(_allowed_root_directories
    ".git"
    ".github"
    ".gplatform-agent"
    "cmake"
    "Levels"
    "ThirdPartyNotices"
)
file(GLOB _root_children LIST_DIRECTORIES TRUE "${_root}/*" "${_root}/.*")
foreach(_child IN LISTS _root_children)
    if(IS_DIRECTORY "${_child}")
        get_filename_component(_name "${_child}" NAME)
        if(NOT _name IN_LIST _allowed_root_directories)
            message(FATAL_ERROR "Unapproved repository-root directory: ${_name}/")
        endif()
    endif()
endforeach()

# Exact file allowlist outside Levels/. Keep automation, repository-wide CMake
# governance, and third-party legal notices explicit. A new file in these
# locations requires an architectural owner and a deliberate policy update.
set(_allowed_root_files
    # Root governance and build entry points.
    ".gitattributes"
    ".gitignore"
    "CMakeLists.txt"
    "CMakePresets.json"
    "README.md"
    "vcpkg-configuration.json"
    "vcpkg.json"

    # Agent/project governance.
    ".gplatform-agent/00_CHATGPT_PROJECT_INSTRUCTIONS.md"
    ".gplatform-agent/01_AGENT_CONSTITUTION.md"
    ".gplatform-agent/02_REPOSITORY_MAP.md"
    ".gplatform-agent/03_ARCHITECTURE_AND_ENGINEERING_STANDARDS.md"
    ".gplatform-agent/04_EXECUTION_LEDGER.md"
    ".gplatform-agent/05_REPOSITORY_INTELLIGENCE.md"
    ".gplatform-agent/06_BUILD_DEPENDENCY_TEST_MATRIX.md"

    # GitHub automation: two inventory scanners and five manual workflows.
    ".github/scripts/level1_missing_files_inventory.py"
    ".github/scripts/missing_files_inventory.py"
    ".github/workflows/android-platform-readiness.yml"
    ".github/workflows/manual-build-failure-diagnostics.yml"
    ".github/workflows/manual-level-1-missing-files-inventory.yml"
    ".github/workflows/manual-missing-files-inventory.yml"
    ".github/workflows/manual-windows-build.yml"
    ".github/scripts/gplatform_ai_repair.py"
    ".github/workflows/manual-windows-build-ai-repair.yml"
    ".github/workflows/manual-gplatform-runtime-build.yml"
    ".github/workflows/manual-gplatform-sequential-tests.yml"

    # Repository-wide CMake policy and installed-package templates.
    "cmake/GPlatformAudioConfig.cmake.in"
    "cmake/GPlatformAudioConfig.cmake.in.README.md"
    "cmake/GPlatformRuntimeConfig.cmake.in"
    "cmake/GPlatformRuntimeConfig.cmake.in.README.md"
    "cmake/PackageWindows.ps1"
    "cmake/TestWindowsDistribution.ps1"
    "cmake/TestWindowsAcceptance.ps1"
    "cmake/VerifyDomainPublicInterfaceOwnership.cmake"
    "cmake/VerifyDomainPublicInterfaceOwnership.cmake.README.md"
    "cmake/VerifyRepositoryLayout.cmake"
    "cmake/VerifyRepositoryLayout.cmake.README.md"
    "cmake/VerifyPhase7RegressionGuards.cmake"
    "cmake/VerifyPhase7RegressionGuards.cmake.README.md"
    "cmake/VerifyTestOwnership.cmake"
    "cmake/VerifyTestOwnership.cmake.README.md"

    # Third-party legal notice; license text must not be treated as product code.
    "ThirdPartyNotices/miniaudio-LICENSE.txt"
)

# Fail on stale allowlist entries as well as unapproved files. This keeps the
# policy synchronized in both directions instead of silently accumulating
# paths that no longer exist.
foreach(_approved_file IN LISTS _allowed_root_files)
    if(NOT EXISTS "${_root}/${_approved_file}" OR IS_DIRECTORY "${_root}/${_approved_file}")
        message(FATAL_ERROR
            "Repository-root allowlist entry is missing or is not a file: ${_approved_file}")
    endif()
endforeach()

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
        # system-local build metadata must all live below a numbered Level owner.
        if(NOT _relative STREQUAL "Levels/TEST_OWNERSHIP_INVENTORY.csv" AND
           NOT _relative MATCHES "^Levels/Level_[0-9]+_[^/]+/" AND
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

# A system is the immediate child directory of one Level. Reject a
# repeated system directory name under another Level so a new parallel owner
# cannot be introduced by copying a system tree across levels.
file(GLOB _level_roots LIST_DIRECTORIES TRUE "${_root}/Levels/Level_*")
set(_owned_system_names)
set(_owned_system_paths)
foreach(_level_root IN LISTS _level_roots)
    if(NOT IS_DIRECTORY "${_level_root}")
        continue()
    endif()
    file(GLOB _level_children LIST_DIRECTORIES TRUE "${_level_root}/*")
    foreach(_system_dir IN LISTS _level_children)
        if(NOT IS_DIRECTORY "${_system_dir}")
            continue()
        endif()
        get_filename_component(_system_name "${_system_dir}" NAME)
        list(FIND _owned_system_names "${_system_name}" _existing_owner)
        if(NOT _existing_owner EQUAL -1)
            list(GET _owned_system_paths ${_existing_owner} _first_owner)
            file(RELATIVE_PATH _first_relative "${_root}" "${_first_owner}")
            file(RELATIVE_PATH _second_relative "${_root}" "${_system_dir}")
            message(FATAL_ERROR
                "System directory '${_system_name}' has multiple Level owners: ${_first_relative} and ${_second_relative}")
        endif()
        list(APPEND _owned_system_names "${_system_name}")
        list(APPEND _owned_system_paths "${_system_dir}")
    endforeach()
endforeach()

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
    file(RELATIVE_PATH _metadata_relative "${_root}" "${_metadata}")
    # "add_subdirectory(src)" and src/CMakeLists.txt are retired only at the
    # repository root. A Level-owned module may legitimately own a local src/.
    if(_metadata_relative STREQUAL "CMakeLists.txt")
        foreach(_root_src_token IN ITEMS "add_subdirectory(src)" "src/CMakeLists.txt")
            string(FIND "${_metadata_text}" "${_root_src_token}" _root_src_found)
            if(NOT _root_src_found EQUAL -1)
                message(FATAL_ERROR
                    "Root build metadata still references retired source path token: ${_root_src_token}")
            endif()
        endforeach()
    endif()
    foreach(_forbidden IN ITEMS
        "\${PROJECT_SOURCE_DIR}/include"
        "\${CMAKE_SOURCE_DIR}/include"
        "\${PROJECT_SOURCE_DIR}/tests/Core/"
        "\${CMAKE_SOURCE_DIR}/tests/Core/"
        "\${PROJECT_SOURCE_DIR}/Config/Profiles/"
        "\${CMAKE_SOURCE_DIR}/Config/Profiles/")
        string(FIND "${_metadata_text}" "${_forbidden}" _found)
        if(NOT _found EQUAL -1)
            message(FATAL_ERROR
                "Build metadata ${_metadata_relative} still references retired repository-root path token: ${_forbidden}")
        endif()
    endforeach()
endforeach()

message(STATUS "GPlatform repository-root allowlist and single-Level placement verified.")
