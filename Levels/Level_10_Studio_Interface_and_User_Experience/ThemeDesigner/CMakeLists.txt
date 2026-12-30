add_library(GPlatformThemeDesigner STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ThemeDesigner.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ThemeDesignerModel.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ThemePreviewSession.cpp"
)
add_library(GPlatform::ThemeDesigner ALIAS GPlatformThemeDesigner)

target_include_directories(GPlatformThemeDesigner
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/CoreEngineRuntime/include"
)
target_compile_definitions(GPlatformThemeDesigner PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformThemeDesigner PUBLIC GPlatformThemeSystem comctl32 comdlg32 user32 gdi32 ole32)
target_compile_features(GPlatformThemeDesigner PUBLIC cxx_std_20)

if(MSVC)
    target_compile_options(GPlatformThemeDesigner PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
endif()

if(GPLATFORM_BUILD_TESTS)
    enable_testing()

    add_executable(GPlatformThemeDesignerTests tests/ThemeDesignerTests.cpp)
    target_link_libraries(GPlatformThemeDesignerTests PRIVATE GPlatformThemeDesigner)
    target_compile_options(GPlatformThemeDesignerTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.ThemeDesigner COMMAND GPlatformThemeDesignerTests)

    add_executable(GPlatformThemePreviewTests tests/ThemePreviewTests.cpp)
    target_link_libraries(GPlatformThemePreviewTests PRIVATE GPlatformThemeDesigner)
    target_compile_options(GPlatformThemePreviewTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.ThemePreview COMMAND GPlatformThemePreviewTests)
endif()
