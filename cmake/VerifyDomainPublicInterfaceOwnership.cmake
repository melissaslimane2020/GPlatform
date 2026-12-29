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
    "Levels/Level_10_Studio_Interface_and_User_Experience/ApplicationComposition/include/GPlatform/Editor/ApplicationCompositionRoot.hpp"
    "Levels/Level_10_Studio_Interface_and_User_Experience/WindowsEditorHost/include/GPlatform/Editor/WindowsEditorHost.hpp"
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

# Catch stale root include roots in complete CMake files, including
# multi-line target_include_directories() declarations. RuntimeExecution is
# excluded because its explicit EXISTS() guard must name the forbidden path
# to prevent that path from being recreated; it does not expose it to a target.
file(GLOB_RECURSE _cmake_files LIST_DIRECTORIES FALSE
    "${_root}/CMakeLists.txt" "${_root}/*/CMakeLists.txt" "${_root}/*.cmake")
set(_legacy_project_include "\${PROJECT_SOURCE_DIR}/include")
set(_legacy_cmake_include "\${CMAKE_SOURCE_DIR}/include")
foreach(_cmake_file IN LISTS _cmake_files)
    if(_cmake_file MATCHES "/RuntimeExecution/CMakeLists\\.txt$" OR
       _cmake_file MATCHES "/Verify[^/]*\\.cmake$" OR
       _cmake_file STREQUAL CMAKE_CURRENT_LIST_FILE)
        continue()
    endif()
    file(READ "${_cmake_file}" _cmake_text)
    string(FIND "${_cmake_text}" "${_legacy_project_include}" _project_path_pos)
    string(FIND "${_cmake_text}" "${_legacy_cmake_include}" _cmake_path_pos)
    if(NOT _project_path_pos EQUAL -1 OR NOT _cmake_path_pos EQUAL -1)
        file(RELATIVE_PATH _relative "${_root}" "${_cmake_file}")
        message(FATAL_ERROR
            "Build metadata still refers to the legacy repository-root include path: ${_relative}")
    endif()
endforeach()

# The process entry point and the Windows message loop are both owned by
# Level 10. The old repository-root src/ entry point was retired; guard the
# canonical owner files instead of requiring that deleted path.
set(_winmain "${_root}/Levels/Level_10_Studio_Interface_and_User_Experience/WindowsEditorHost/src/WinMain.cpp")
set(_windows_host "${_root}/Levels/Level_10_Studio_Interface_and_User_Experience/WindowsEditorHost/src/WindowsEditorHost.cpp")
set(_composition_root "${_root}/Levels/Level_10_Studio_Interface_and_User_Experience/ApplicationComposition/src/ApplicationCompositionRoot.cpp")
foreach(_required_file IN ITEMS "${_winmain}" "${_windows_host}" "${_composition_root}")
    if(NOT EXISTS "${_required_file}")
        message(FATAL_ERROR "Level 10 application host file is missing: ${_required_file}")
    endif()
endforeach()
file(READ "${_winmain}" _winmain_text)
file(READ "${_windows_host}" _windows_host_text)
if(NOT _winmain_text MATCHES "wWinMain" OR
   _winmain_text MATCHES "WindowProcedure|RunEditor|g_runtime|g_gameRuntime|g_scenes|g_project|g_assets")
    message(FATAL_ERROR "Level 10 WinMain must remain a thin process entry point.")
endif()
if(_windows_host_text MATCHES "wWinMain" OR
   NOT _windows_host_text MATCHES "RunWindowsEditorHost" OR
   NOT _windows_host_text MATCHES "RegisterApplicationCompositionStages")
    message(FATAL_ERROR "The Level 10 Windows editor host must delegate lifecycle to ApplicationComposition.")
endif()

message(STATUS "GPlatform domain public-interface ownership verified.")
