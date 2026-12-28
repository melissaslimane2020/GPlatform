add_library(GPlatformWorldStateSynchronization INTERFACE)
target_compile_features(GPlatformWorldStateSynchronization INTERFACE cxx_std_20)

target_link_libraries(GPlatformWorldStateSynchronization INTERFACE
    GPlatform::Level1::EventBus
    GPlatform::WorldSystemScheduler
)

target_include_directories(GPlatformWorldStateSynchronization INTERFACE
    "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SystemScheduler/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/EventBus/include"
)
