# Test targets owned by AssetReferenceResolution.

    add_executable(GPlatformJobSystemFailureRecoveryTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/JobSystem/Tests/FailureRecovery/JobSystemFailureRecoveryTests.cpp
    )
    target_link_libraries(GPlatformJobSystemFailureRecoveryTests PRIVATE GPlatformJobSystem)
    target_compile_options(GPlatformJobSystemFailureRecoveryTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.JobSystemFailureRecovery COMMAND GPlatformJobSystemFailureRecoveryTests)

    add_executable(GPlatformJobSystemStressTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/JobSystem/Tests/Stress/JobSystemStressTests.cpp
    )
    target_link_libraries(GPlatformJobSystemStressTests PRIVATE GPlatformJobSystem)
    target_compile_options(GPlatformJobSystemStressTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.JobSystemStress COMMAND GPlatformJobSystemStressTests)
    set_tests_properties(GPlatform.JobSystemStress PROPERTIES LABELS "jobs;stress;concurrency" TIMEOUT 120)
