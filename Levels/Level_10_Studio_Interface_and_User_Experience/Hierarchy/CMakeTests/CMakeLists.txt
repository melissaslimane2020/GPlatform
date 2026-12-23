# Test targets owned by Level_10_Studio_Interface_and_User_Experience / Hierarchy; included only by the repository test configuration.

    add_executable(GPlatformWorldHierarchyTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/Hierarchy/tests/WorldHierarchyManagerTests.cpp
    )
    target_include_directories(GPlatformWorldHierarchyTests PRIVATE
        "${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/Hierarchy/include"
    )
    target_compile_options(GPlatformWorldHierarchyTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformWorldHierarchyTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.WorldHierarchy COMMAND GPlatformWorldHierarchyTests)
