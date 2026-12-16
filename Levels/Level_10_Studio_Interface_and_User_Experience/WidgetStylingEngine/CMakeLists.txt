add_library(GPlatformWidgetStylingEngine STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/WidgetStylingEngine.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Win32WidgetStylingAdapter.cpp"
)
add_library(GPlatform::WidgetStylingEngine ALIAS GPlatformWidgetStylingEngine)

# Win32 styling uses the shared ThemePalette/ThemeMetrics value types, while
# the engine and native adapter implementation are owned exclusively here.
target_include_directories(GPlatformWidgetStylingEngine
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/../ThemeSystem/include"
)
target_compile_definitions(GPlatformWidgetStylingEngine PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformWidgetStylingEngine PUBLIC comctl32 user32 gdi32)
target_compile_features(GPlatformWidgetStylingEngine PUBLIC cxx_std_20)

if(MSVC)
    target_compile_options(GPlatformWidgetStylingEngine PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
endif()

if(GPLATFORM_BUILD_TESTS)
    enable_testing()

    add_executable(GPlatformWidgetStylingEngineTests tests/WidgetStylingEngineTests.cpp)
    target_link_libraries(GPlatformWidgetStylingEngineTests PRIVATE GPlatformWidgetStylingEngine)
    target_compile_options(GPlatformWidgetStylingEngineTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.WidgetStylingEngine COMMAND GPlatformWidgetStylingEngineTests)

    add_executable(GPlatformWin32WidgetStylingAdapterTests tests/Win32WidgetStylingAdapterTests.cpp)
    target_link_libraries(GPlatformWin32WidgetStylingAdapterTests PRIVATE GPlatformWidgetStylingEngine)
    target_compile_options(GPlatformWin32WidgetStylingAdapterTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.Win32WidgetStylingAdapter COMMAND GPlatformWin32WidgetStylingAdapterTests)
endif()
