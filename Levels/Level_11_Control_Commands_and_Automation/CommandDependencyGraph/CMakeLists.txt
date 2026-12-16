add_library(GPlatformCommandDependencyGraph INTERFACE)
target_include_directories(GPlatformCommandDependencyGraph INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include"
    "${PROJECT_SOURCE_DIR}/include"
)

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformCommandDependencyGraphTests
        tests/CommandDependencyGraphTests.cpp
    )
    target_link_libraries(GPlatformCommandDependencyGraphTests PRIVATE GPlatformCommandDependencyGraph)
    if(MSVC)
        target_compile_options(GPlatformCommandDependencyGraphTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    endif()
    add_test(NAME GPlatform.CommandDependencyGraph COMMAND GPlatformCommandDependencyGraphTests)
endif()
