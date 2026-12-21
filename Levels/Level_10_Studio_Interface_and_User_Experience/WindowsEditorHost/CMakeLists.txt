# Level 10 owns the Windows editor host, executable entry point, and composition.
add_subdirectory(../WorldEditorWindow)
add_subdirectory(../ThemeSystem)
add_subdirectory(../ThemeDesigner)
add_subdirectory(../ThemeProfilesRepository)
add_subdirectory(../EditorUI)
add_subdirectory(../ApplicationComposition)
add_subdirectory(../AudioEditorWindow)

add_executable(GPlatform WIN32
    src/WinMain.cpp
    "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/src/Scene/SceneCommandProcessor.cpp"
    "${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimeDiagnostics/integrations/editor/LogViewerWindow.cpp"
    "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelinePlaybackRuntime/src/TimelinePlaybackRuntime.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/WindowsEditorHost.cpp"
)
add_executable(GPlatform::Editor ALIAS GPlatform)
target_include_directories(GPlatform PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/Direct3D11RenderCore/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/Direct3D12Backend/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/Viewport3D/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/ModelRendering/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/KeyframesAndTemporalAutomation/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/ColorCorrection/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/ColorGrading/include"
)
target_compile_definitions(GPlatform PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX GPLATFORM_VERSION=L"${PROJECT_VERSION}")
target_link_libraries(GPlatform PRIVATE
    GPlatformRuntime GPlatformEditorApplicationComposition GPlatformEditorUI
    GPlatformWorldEditorWindow GPlatformAudioEditorWindow GPlatformScreenRecorder
    GPlatformViewport3D GPlatformD3D11RenderCore GPlatformModelRendering
    shell32 user32 gdi32 comctl32 comdlg32 ole32 d3d11 dxgi d3dcompiler
    windowscodecs mfplat mfreadwrite mfuuid uuid propsys
)
if(MSVC)
    set_property(TARGET GPlatform PROPERTY MSVC_RUNTIME_LIBRARY "${GPLATFORM_MSVC_RUNTIME_LIBRARY}")
    target_compile_options(GPlatform PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatform PRIVATE /WX)
    endif()
else()
    message(FATAL_ERROR "The current Windows toolchain is unsupported. Use MSVC from Visual Studio 2022.")
endif()
