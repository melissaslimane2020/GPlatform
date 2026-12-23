# Test targets owned by Level_1_Foundation / DependencyGraph; included only by the repository test configuration.
add_executable(GPlatformSubsystemDependencyTests
    ${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/DependencyGraph/tests/SubsystemDependencyGraphTests.cpp
)
target_link_libraries(GPlatformSubsystemDependencyTests
    PRIVATE GPlatform::Subsystems
)
target_compile_features(GPlatformSubsystemDependencyTests PRIVATE cxx_std_20)
if(MSVC)
    target_compile_options(GPlatformSubsystemDependencyTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
else()
    target_compile_options(GPlatformSubsystemDependencyTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
endif()
add_test(NAME GPlatform.SubsystemDependencies COMMAND GPlatformSubsystemDependencyTests)
set_tests_properties(GPlatform.SubsystemDependencies PROPERTIES
    LABELS "dependency-graph;subsystems;unit"
    TIMEOUT 30
)
