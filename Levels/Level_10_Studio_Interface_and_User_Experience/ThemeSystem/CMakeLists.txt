add_library(GPlatformThemeSystem STATIC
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
)
add_library(GPlatform::ThemeSystem ALIAS GPlatformThemeSystem)

target_include_directories(GPlatformThemeSystem
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_compile_definitions(GPlatformThemeSystem PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformThemeSystem PUBLIC comctl32 comdlg32 user32 gdi32 ole32)
target_compile_features(GPlatformThemeSystem PUBLIC cxx_std_20)

if(MSVC)
    target_compile_options(GPlatformThemeSystem PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
endif()

if(GPLATFORM_BUILD_TESTS)
    enable_testing()

    foreach(test_target IN ITEMS
        GPlatformThemeTests
        GPlatformThemeDesignerTests
        GPlatformThemePreviewTests
        GPlatformThemeProfileTests
        GPlatformThemeLayoutTests
        GPlatformThemeTokenTests
        GPlatformWidgetStylingEngineTests
        GPlatformWin32WidgetStylingAdapterTests
    )
        # Targets are declared below and remain owned by this module.
    endforeach()

    add_executable(GPlatformThemeTests tests/ThemeTests.cpp)
    target_link_libraries(GPlatformThemeTests PRIVATE GPlatformThemeSystem)
    target_compile_options(GPlatformThemeTests PRIVATE /W4 /permissive- /Zc:cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.Theme COMMAND GPlatformThemeTests)

    add_executable(GPlatformThemeDesignerTests tests/ThemeDesignerTests.cpp)
    target_link_libraries(GPlatformThemeDesignerTests PRIVATE GPlatformThemeSystem)
    target_compile_options(GPlatformThemeDesignerTests PRIVATE /W4 /permissive- /Zc:cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.ThemeDesigner COMMAND GPlatformThemeDesignerTests)

    add_executable(GPlatformThemePreviewTests tests/ThemePreviewTests.cpp)
    target_link_libraries(GPlatformThemePreviewTests PRIVATE GPlatformThemeSystem)
    target_compile_options(GPlatformThemePreviewTests PRIVATE /W4 /permissive- /Zc:cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.ThemePreview COMMAND GPlatformThemePreviewTests)

    add_executable(GPlatformThemeProfileTests tests/ThemeProfileTests.cpp)
    target_link_libraries(GPlatformThemeProfileTests PRIVATE GPlatformThemeSystem)
    target_compile_options(GPlatformThemeProfileTests PRIVATE /W4 /permissive- /Zc:cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.ThemeProfiles COMMAND GPlatformThemeProfileTests)

    add_executable(GPlatformThemeLayoutTests tests/ThemeLayoutTests.cpp)
    target_include_directories(GPlatformThemeLayoutTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_compile_options(GPlatformThemeLayoutTests PRIVATE /W4 /permissive- /Zc:cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.ThemeLayout COMMAND GPlatformThemeLayoutTests)

    add_executable(GPlatformThemeTokenTests tests/ThemeTokenTests.cpp)
    target_link_libraries(GPlatformThemeTokenTests PRIVATE GPlatformThemeSystem)
    target_compile_options(GPlatformThemeTokenTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.ThemeTokens COMMAND GPlatformThemeTokenTests)

    add_executable(GPlatformWidgetStylingEngineTests tests/WidgetStylingEngineTests.cpp)
    target_link_libraries(GPlatformWidgetStylingEngineTests PRIVATE GPlatformThemeSystem)
    target_compile_options(GPlatformWidgetStylingEngineTests PRIVATE /W4 /permissive- /Zc:cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.WidgetStylingEngine COMMAND GPlatformWidgetStylingEngineTests)

    add_executable(GPlatformWin32WidgetStylingAdapterTests tests/Win32WidgetStylingAdapterTests.cpp)
    target_link_libraries(GPlatformWin32WidgetStylingAdapterTests PRIVATE GPlatformThemeSystem)
    target_compile_options(GPlatformWin32WidgetStylingAdapterTests PRIVATE /W4 /permissive- /Zc:cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.Win32WidgetStylingAdapter COMMAND GPlatformWin32WidgetStylingAdapterTests)
endif()
