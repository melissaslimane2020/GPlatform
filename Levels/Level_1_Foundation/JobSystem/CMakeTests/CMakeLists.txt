# Test targets owned by Level_1_Foundation / JobSystem; included only by the repository test configuration.

    add_executable(GPlatformCoreTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/JobSystem/Tests/Integration/JobSystemTests.cpp
    )
    target_link_libraries(GPlatformCoreTests PRIVATE GPlatformJobSystem)
    target_compile_options(GPlatformCoreTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    add_test(NAME GPlatform.JobSystem COMMAND GPlatformCoreTests)

    add_executable(GPlatformJobSynchronizationTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/JobSystem/Tests/Concurrency/JobSynchronizationTests.cpp
    )
    target_compile_options(GPlatformJobSynchronizationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformJobSynchronizationTests PRIVATE GPlatformJobSystem)
    add_test(NAME GPlatform.JobSynchronization COMMAND GPlatformJobSynchronizationTests)

    add_executable(GPlatformJobContinuationTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/JobSystem/Tests/Unit/JobContinuationTests.cpp
    )
    target_compile_options(GPlatformJobContinuationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformJobContinuationTests PRIVATE GPlatformJobSystem)
    add_test(NAME GPlatform.JobContinuation COMMAND GPlatformJobContinuationTests)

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

    add_executable(GPlatformJobGroupRuntimeTaskCoordinatorTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/JobSystem/Tests/Integration/JobGroupRuntimeTaskCoordinatorTests.cpp
    )
    target_link_libraries(GPlatformJobGroupRuntimeTaskCoordinatorTests PRIVATE GPlatformJobSystem)
    target_compile_options(GPlatformJobGroupRuntimeTaskCoordinatorTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.JobGroupRuntimeTaskCoordinator COMMAND GPlatformJobGroupRuntimeTaskCoordinatorTests)

    add_executable(GPlatformJobSystemShutdownAdmissionRaceTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/JobSystem/Tests/Concurrency/JobSystemShutdownAdmissionRaceTests.cpp
    )
    target_link_libraries(GPlatformJobSystemShutdownAdmissionRaceTests PRIVATE GPlatformJobSystem)
    target_compile_options(GPlatformJobSystemShutdownAdmissionRaceTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.JobSystemShutdownAdmissionRace COMMAND GPlatformJobSystemShutdownAdmissionRaceTests)
    set_tests_properties(GPlatform.JobSystemShutdownAdmissionRace PROPERTIES LABELS "jobs;concurrency;shutdown" TIMEOUT 60)

    add_executable(GPlatformJobSystemFailureHandlerIsolationTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/JobSystem/Tests/FailureRecovery/JobSystemFailureHandlerIsolationTests.cpp
    )
    target_link_libraries(GPlatformJobSystemFailureHandlerIsolationTests PRIVATE GPlatformJobSystem)
    target_compile_options(GPlatformJobSystemFailureHandlerIsolationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.JobSystemFailureHandlerIsolation COMMAND GPlatformJobSystemFailureHandlerIsolationTests)
    set_tests_properties(GPlatform.JobSystemFailureHandlerIsolation PROPERTIES LABELS "jobs;failure-recovery;shutdown" TIMEOUT 30)
