# WorldPersistence owns serialization implementation for Level 3 world/scene data.
add_library(GPlatformWorldPersistenceObjects OBJECT src/Scene/SceneSerializer.cpp)
gplatform_configure_runtime_object(GPlatformWorldPersistenceObjects)
target_include_directories(GPlatformWorldPersistenceObjects PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/EventBus/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/include"
)
target_sources(GPlatformRuntime PRIVATE $<TARGET_OBJECTS:GPlatformWorldPersistenceObjects>)
