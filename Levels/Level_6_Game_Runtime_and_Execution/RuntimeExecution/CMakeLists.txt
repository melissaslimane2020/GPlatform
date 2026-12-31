foreach(_required IN ITEMS
    "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/Input/InputSystem.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/Runtime/FixedTimestepLoop.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/Runtime/FrameExecutionPipeline.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/Runtime/Internal/GameRuntime.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/Core/EngineRuntime.hpp")
    if(NOT EXISTS "${_required}")
        message(FATAL_ERROR "Level 6 runtime contract is missing: ${_required}")
    endif()
endforeach()

string(CONCAT _legacy_root_include "${PROJECT_SOURCE_DIR}/" "include")
foreach(_legacy IN ITEMS
    "${_legacy_root_include}/GPlatform/Input/InputSystem.hpp"
    "${_legacy_root_include}/GPlatform/Runtime/FixedTimestepLoop.hpp"
    "${_legacy_root_include}/GPlatform/Runtime/FrameExecutionPipeline.hpp"
    "${_legacy_root_include}/GPlatform/Runtime/Internal/GameRuntime.hpp"
    "${_legacy_root_include}/GPlatform/Core/EngineRuntime.hpp")
    if(EXISTS "${_legacy}")
        message(FATAL_ERROR "Duplicate runtime contract found outside Levels: ${_legacy}")
    endif()
endforeach()

add_library(GPlatformRuntimeExecution INTERFACE)
target_compile_features(GPlatformRuntimeExecution INTERFACE cxx_std_20)
target_include_directories(GPlatformRuntimeExecution INTERFACE
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/EventBus/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/CoreEngineRuntime/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/Configuration/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/MemoryResources/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/JobSystem/Public>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/TracingProfiling/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/GameSessionController/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/GPlatform/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/LoggingDiagnostics/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/LoggingDiagnostics/integrations/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SystemScheduler/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/Hierarchy/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldPersistence/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneRuntimeSynchronization/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetReferenceResolution/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ProjectManagement/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/VoiceManagement/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/LoggingDiagnostics/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
)
# RuntimeExecution publishes Level 6 contracts and the editor compatibility facade.
# Implementations remain owned by the Level 1 foundation targets.
target_link_libraries(GPlatformRuntimeExecution INTERFACE
    GPlatformLevel1EventBus
    GPlatformJobSystem
    $<BUILD_INTERFACE:GPlatformConfiguration>
    $<INSTALL_INTERFACE:GPlatform::Configuration>
    $<BUILD_INTERFACE:GPlatformLevel1MemoryResources>
    $<INSTALL_INTERFACE:EngineMemory::EngineMemory>
)
install(TARGETS GPlatformRuntimeExecution EXPORT GPlatformRuntimeTargets)
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform"
    PATTERN "Internal" EXCLUDE)
