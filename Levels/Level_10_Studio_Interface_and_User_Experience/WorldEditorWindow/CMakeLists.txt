add_library(GPlatformWorldEditorWindow STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/WorldEditorWindow.cpp"
)

target_include_directories(GPlatformWorldEditorWindow
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/include"
    PRIVATE
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldPersistence/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/Hierarchy/include"
)

target_compile_definitions(GPlatformWorldEditorWindow PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)

target_link_libraries(GPlatformWorldEditorWindow
    PUBLIC GPlatformRuntime
    PRIVATE comctl32 comdlg32 user32 gdi32 ole32
)

if(MSVC)
    target_compile_options(GPlatformWorldEditorWindow PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
endif()
