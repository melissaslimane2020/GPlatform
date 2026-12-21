add_library(GPlatformWorldStreaming INTERFACE)

target_include_directories(GPlatformWorldStreaming INTERFACE
    "${PROJECT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldStreaming/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SystemScheduler/include"
)
