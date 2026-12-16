add_library(GPlatformEditorUI STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/CreatorStudioWindow.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/EditorPanels.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Theme.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ThemeChangeDispatcher.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ThemeDesigner.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ThemeDesignerModel.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ThemePreviewSession.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ThemeProfile.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ThemeProfilesDialog.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ThemeRepository.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ThemeTokens.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/WidgetStylingEngine.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Win32WidgetStylingAdapter.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/WorldEditorWindow.cpp"
)

target_include_directories(GPlatformEditorUI
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Workstation/include"
)

target_compile_definitions(GPlatformEditorUI PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)

target_link_libraries(GPlatformEditorUI
    PUBLIC GPlatformRuntime
    PRIVATE comctl32 comdlg32 user32 gdi32 ole32
)

if(MSVC)
    target_compile_options(GPlatformEditorUI PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
endif()
