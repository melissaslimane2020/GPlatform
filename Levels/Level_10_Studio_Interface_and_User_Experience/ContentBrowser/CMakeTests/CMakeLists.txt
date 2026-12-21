# Test targets owned by Level_10_Studio_Interface_and_User_Experience / ContentBrowser; included only by the repository test configuration.

    add_executable(GPlatformContentBrowserTests ${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/ContentBrowser/tests/ContentBrowserTests.cpp)
    target_compile_definitions(GPlatformContentBrowserTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformContentBrowserTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformContentBrowserTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.ContentBrowser COMMAND GPlatformContentBrowserTests)
