add_library(GPlatformEditorUI STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/CreatorStudioWindow.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/EditorPanels.cpp"
)

target_include_directories(GPlatformEditorUI
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/include"
)

target_compile_definitions(GPlatformEditorUI PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)

target_link_libraries(GPlatformEditorUI
    PUBLIC GPlatformRuntime GPlatformCommandScheduling GPlatformThemeSystem GPlatformThemeDesigner GPlatformThemeProfilesRepository
    PRIVATE comctl32 comdlg32 user32 gdi32 ole32
)

if(MSVC)
    target_compile_options(GPlatformEditorUI PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
endif()
