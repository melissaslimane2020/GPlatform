cmake_minimum_required(VERSION 3.25)

if(NOT DEFINED REPOSITORY_ROOT OR REPOSITORY_ROOT STREQUAL "")
    message(FATAL_ERROR "REPOSITORY_ROOT must point to the GPlatform checkout.")
endif()

file(REAL_PATH "${REPOSITORY_ROOT}" _root)
set(_legacy_root_include "${_root}/include")
if(EXISTS "${_legacy_root_include}")
    message(FATAL_ERROR
        "A repository-root include tree is forbidden. Public C++ interfaces must live under Levels/<owner>/: ${_legacy_root_include}")
endif()

# These files define the canonical domain contracts. Their locations are part
# of the ownership boundary and must not silently drift or be copied elsewhere.
set(_canonical_headers
    "Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include/GPlatform/Project/AssetReference.hpp"
    "Levels/Level_3_3D_World_and_Scenes/ECSWorld/include/GPlatform/Scene/World.hpp"
    "Levels/Level_3_3D_World_and_Scenes/SceneManager/include/GPlatform/Scene/Scene.hpp"
    "Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include/GPlatform/Input/InputSystem.hpp"
    "Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include/GPlatform/Runtime/FixedTimestepLoop.hpp"
    "Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include/GPlatform/Runtime/FrameExecutionPipeline.hpp"
    "Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include/GPlatform/Runtime/Internal/GameRuntime.hpp"
    "Levels/Level_6_Game_Runtime_and_Execution/GameSessionController/include/GPlatform/Runtime/GameSessionController.hpp"
    "Levels/Level_6_Game_Runtime_and_Execution/EngineRuntime/CoreEngineRuntime/Public/Engine/Runtime/Engine.hpp"
)
foreach(_relative IN LISTS _canonical_headers)
    if(NOT EXISTS "${_root}/${_relative}")
        message(FATAL_ERROR "Canonical domain interface is missing: ${_relative}")
    endif()
endforeach()

# A public C/C++ header outside Levels is a second, unowned publication surface.
file(GLOB_RECURSE _all_headers LIST_DIRECTORIES FALSE
    "${_root}/*.h" "${_root}/*.hh" "${_root}/*.hpp" "${_root}/*.hxx")
foreach(_header IN LISTS _all_headers)
    file(RELATIVE_PATH _relative "${_root}" "${_header}")
    if(NOT _relative MATCHES "^Levels/")
        message(FATAL_ERROR
            "Public/header source found outside its owning level: ${_relative}")
    endif()
endforeach()

# Catch stale build-target include roots without rejecting intentional existence
# guards that merely verify the old directory stays absent.
file(GLOB_RECURSE _cmake_files LIST_DIRECTORIES FALSE
    "${_root}/CMakeLists.txt" "${_root}/*/CMakeLists.txt" "${_root}/*.cmake")
set(_legacy_project_include "\${PROJECT_SOURCE_DIR}/include")
set(_legacy_cmake_include "\${CMAKE_SOURCE_DIR}/include")
foreach(_cmake_file IN LISTS _cmake_files)
    file(STRINGS "${_cmake_file}" _cmake_lines)
    foreach(_line IN LISTS _cmake_lines)
        if(_line MATCHES "(target_)?include_directories")
            string(FIND "${_line}" "${_legacy_project_include}" _project_path_pos)
            string(FIND "${_line}" "${_legacy_cmake_include}" _cmake_path_pos)
            if(NOT _project_path_pos EQUAL -1 OR NOT _cmake_path_pos EQUAL -1)
                file(RELATIVE_PATH _relative "${_root}" "${_cmake_file}")
                message(FATAL_ERROR
                    "Build target still consumes the legacy repository-root include path in ${_relative}: ${_line}")
            endif()
        endif()
    endforeach()
endforeach()

message(STATUS "GPlatform domain public-interface ownership verified.")
