# Level 10 owns the Windows editor host, executable entry point, and composition.
add_subdirectory(../WorldEditorWindow "${CMAKE_CURRENT_BINARY_DIR}/WorldEditorWindow")
add_subdirectory(../ThemeSystem "${CMAKE_CURRENT_BINARY_DIR}/ThemeSystem")
add_subdirectory(../ThemeDesigner "${CMAKE_CURRENT_BINARY_DIR}/ThemeDesigner")
# ThemeSystem's integration test exercises the ThemeDesigner entry point.
if(TARGET GPlatformThemeTests)
    target_link_libraries(GPlatformThemeTests PRIVATE GPlatformThemeDesigner)
endif()
add_subdirectory(../ThemeProfilesRepository "${CMAKE_CURRENT_BINARY_DIR}/ThemeProfilesRepository")
add_subdirectory(../EditorUI "${CMAKE_CURRENT_BINARY_DIR}/EditorUI")
add_subdirectory(../ApplicationComposition "${CMAKE_CURRENT_BINARY_DIR}/ApplicationComposition")
add_subdirectory(../AudioEditorWindow "${CMAKE_CURRENT_BINARY_DIR}/AudioEditorWindow")

# Keep the process entry point independently linkable so its COM/host hand-off
# contract can be exercised by the owning module's integration tests.
add_library(GPlatformWindowsEditorHostEntryPoint STATIC
    src/WinMain.cpp
)
add_library(GPlatform::WindowsEditorHostEntryPoint ALIAS GPlatformWindowsEditorHostEntryPoint)
target_include_directories(GPlatformWindowsEditorHostEntryPoint PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_compile_definitions(GPlatformWindowsEditorHostEntryPoint PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
)
target_link_libraries(GPlatformWindowsEditorHostEntryPoint PUBLIC ole32 user32)

add_executable(GPlatform WIN32
    "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/src/Scene/SceneCommandProcessor.cpp"
    "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/LoggingDiagnostics/integrations/editor/LogViewerWindow.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/WindowsEditorHost.cpp"
)
add_executable(GPlatform::Editor ALIAS GPlatform)
target_include_directories(GPlatform PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    # AsyncSceneLoader is owned by Level 3; expose its canonical public include root
    # to the editor host without duplicating the scene-loading contract in Level 10.
    "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/AsyncSceneLoading/include"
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
    GPlatformWindowsEditorHostEntryPoint
    GPlatformRuntime GPlatformDiagnostics GPlatformEditorApplicationComposition GPlatformEditorUI
    GPlatformWorldEditorWindow GPlatformAudioEditorWindow GPlatformScreenRecorder
    GPlatformViewport3D GPlatform::ViewportTools GPlatformD3D11RenderCore GPlatformModelRendering
    shell32 user32 gdi32 comctl32 comdlg32 ole32 d3d11 dxgi d3dcompiler
    windowscodecs mfplat mfreadwrite mfuuid uuid propsys
)

# The canonical product executable name is also the portable payload name.
# The portable install component owns a complete application directory and
# gathers non-system runtime DLL dependencies beside GPlatform.exe. It does
# not consume either installer package or any source/build-tree path.
set_target_properties(GPlatform PROPERTIES OUTPUT_NAME "GPlatform")
install(TARGETS GPlatform
    RUNTIME_DEPENDENCY_SET GPlatformPortableRuntimeDependencies
    RUNTIME DESTINATION "GPlatform"
    COMPONENT Portable
)
install(RUNTIME_DEPENDENCY_SET GPlatformPortableRuntimeDependencies
    DESTINATION "GPlatform"
    COMPONENT Portable
    PRE_EXCLUDE_REGEXES
        "api-ms-.*"
        "ext-ms-.*"
    POST_EXCLUDE_REGEXES
        ".*[Ww][Ii][Nn][Dd][Oo][Ww][Ss]/[Ss][Yy][Ss][Tt][Ee][Mm]32/.*"
        ".*[Ww][Ii][Nn][Dd][Oo][Ww][Ss]/[Ss][Yy][Ss][Ww][Oo][Ww]64/.*"
)
if(MSVC)
    foreach(target IN ITEMS GPlatform GPlatformWindowsEditorHostEntryPoint)
        set_property(TARGET ${target} PROPERTY MSVC_RUNTIME_LIBRARY "${GPLATFORM_MSVC_RUNTIME_LIBRARY}")
        target_compile_options(${target} PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
        if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    endforeach()
else()
    message(FATAL_ERROR "The current Windows toolchain is unsupported. Use MSVC from Visual Studio 2022.")
endif()

if(GPLATFORM_BUILD_TESTS)
    add_subdirectory(tests/Integration)
endif()
