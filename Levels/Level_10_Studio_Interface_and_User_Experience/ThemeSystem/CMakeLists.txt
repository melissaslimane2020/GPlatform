add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../WidgetStylingEngine"
    "${CMAKE_CURRENT_BINARY_DIR}/WidgetStylingEngine")

add_library(GPlatformThemeSystem STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Theme.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ThemeChangeDispatcher.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ThemeTokens.cpp"
)
add_library(GPlatform::ThemeSystem ALIAS GPlatformThemeSystem)

target_include_directories(GPlatformThemeSystem
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/../ThemeDesigner/include"
)
target_compile_definitions(GPlatformThemeSystem PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformThemeSystem
    PUBLIC GPlatformWidgetStylingEngine comctl32 comdlg32 user32 gdi32 ole32
)
target_compile_features(GPlatformThemeSystem PUBLIC cxx_std_20)

if(MSVC)
    target_compile_options(GPlatformThemeSystem PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
endif()

if(GPLATFORM_BUILD_TESTS)
    enable_testing()

    add_executable(GPlatformThemeTests tests/ThemeTests.cpp)
    target_link_libraries(GPlatformThemeTests PRIVATE GPlatformThemeSystem)
    target_compile_options(GPlatformThemeTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.Theme COMMAND GPlatformThemeTests)

    add_executable(GPlatformThemeLayoutTests tests/ThemeLayoutTests.cpp)
    target_include_directories(GPlatformThemeLayoutTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_compile_options(GPlatformThemeLayoutTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.ThemeLayout COMMAND GPlatformThemeLayoutTests)

    add_executable(GPlatformThemeTokenTests tests/ThemeTokenTests.cpp)
    target_link_libraries(GPlatformThemeTokenTests PRIVATE GPlatformThemeSystem)
    target_compile_options(GPlatformThemeTokenTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.ThemeTokens COMMAND GPlatformThemeTokenTests)
endif()
