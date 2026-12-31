add_library(GPlatformThemeProfilesRepository STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ThemeProfile.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ThemeProfilesDialog.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ThemeRepository.cpp"
)
add_library(GPlatform::ThemeProfilesRepository ALIAS GPlatformThemeProfilesRepository)

target_include_directories(GPlatformThemeProfilesRepository
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_compile_definitions(GPlatformThemeProfilesRepository PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformThemeProfilesRepository
    PUBLIC GPlatformThemeSystem GPlatformThemeDesigner
    PRIVATE comctl32 comdlg32 user32 gdi32 ole32
)
target_compile_features(GPlatformThemeProfilesRepository PUBLIC cxx_std_20)

if(MSVC)
    target_compile_options(GPlatformThemeProfilesRepository PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
endif()

if(GPLATFORM_BUILD_TESTS)
    enable_testing()

    add_executable(GPlatformThemeProfilesRepositoryTests tests/ThemeProfileTests.cpp)
    target_link_libraries(GPlatformThemeProfilesRepositoryTests PRIVATE GPlatformThemeProfilesRepository ole32)
    target_compile_options(GPlatformThemeProfilesRepositoryTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.ThemeProfilesRepository COMMAND GPlatformThemeProfilesRepositoryTests)
endif()
