# Test targets owned by Level_1_Foundation / DependencyGraph; included only by the repository test configuration.

    add_executable(GPlatformSubsystemDependencyTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/DependencyGraph/tests/SubsystemDependencyGraphTests.cpp
    )
    target_compile_options(GPlatformSubsystemDependencyTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.SubsystemDependencies COMMAND GPlatformSubsystemDependencyTests)
