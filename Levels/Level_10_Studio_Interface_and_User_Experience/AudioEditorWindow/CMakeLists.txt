# System 90 — Audio Editor Window.
# Level 10 owns the editor presentation adapter; Level 7 owns preview-control behavior.
add_library(GPlatformAudioEditorWindow STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/AudioEditorWindow.cpp"
)

target_include_directories(GPlatformAudioEditorWindow
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/include"
)

target_compile_definitions(GPlatformAudioEditorWindow PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)

target_link_libraries(GPlatformAudioEditorWindow
    PUBLIC GPlatformRuntime GPlatformEditorUI GPlatformAudioWorkstation
    PRIVATE comctl32 comdlg32 user32 gdi32 ole32
)

if(MSVC)
    target_compile_options(GPlatformAudioEditorWindow PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
endif()
