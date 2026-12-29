if(NOT TARGET GPlatformRuntime)
    message(FATAL_ERROR "WorldRuntimeManagement requires the GPlatformRuntime target from Level 3.")
endif()

foreach(_required IN ITEMS
    "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/Scene/MultiWorldManager.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/Scene/WorldLifecycleManager.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/Scene/WorldPartitioningSystem.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/Scene/WorldRuntimeIsolation.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/Scene/WorldTimeManagement.hpp")
    if(NOT EXISTS "${_required}")
        message(FATAL_ERROR "Level 3 world runtime contract is missing: ${_required}")
    endif()
endforeach()

string(CONCAT _legacy_root_include "${PROJECT_SOURCE_DIR}/" "include")
foreach(_legacy IN ITEMS
    "${_legacy_root_include}/GPlatform/Scene/MultiWorldManager.hpp"
    "${_legacy_root_include}/GPlatform/Scene/WorldLifecycleManager.hpp"
    "${_legacy_root_include}/GPlatform/Scene/WorldPartitioningSystem.hpp"
    "${_legacy_root_include}/GPlatform/Scene/WorldRuntimeIsolation.hpp"
    "${_legacy_root_include}/GPlatform/Scene/WorldTimeManagement.hpp")
    if(EXISTS "${_legacy}")
        message(FATAL_ERROR "Duplicate world runtime contract found outside Levels: ${_legacy}")
    endif()
endforeach()

if(NOT EXISTS "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include/GPlatform/Project/AssetReference.hpp")
    message(FATAL_ERROR "Level 2 AssetRegistry must own the canonical AssetReference contract.")
endif()
if(EXISTS "${_legacy_root_include}/GPlatform/Project/AssetReference.hpp")
    message(FATAL_ERROR "Duplicate AssetReference contract exists outside Levels.")
endif()

add_library(GPlatformWorldRuntimeManagement INTERFACE)
target_compile_features(GPlatformWorldRuntimeManagement INTERFACE cxx_std_20)
target_include_directories(GPlatformWorldRuntimeManagement INTERFACE
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/MemoryResources/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/EventBus/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SystemScheduler/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldStreaming/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneWorldTransition/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
)
target_link_libraries(GPlatformRuntime PUBLIC GPlatformWorldRuntimeManagement)
install(TARGETS GPlatformWorldRuntimeManagement EXPORT GPlatformRuntimeTargets)
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
