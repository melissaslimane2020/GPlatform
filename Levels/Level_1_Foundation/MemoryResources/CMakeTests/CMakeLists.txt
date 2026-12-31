# Test targets owned by Level_1_Foundation / MemoryResources; included only by the repository test configuration.

    add_executable(GPlatformEngineResourceGovernanceTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/MemoryResources/Tests/Integration/EngineResourceGovernanceTests.cpp
    )
    target_link_libraries(GPlatformEngineResourceGovernanceTests PRIVATE
        GPlatformRuntime GPlatformLevel1MemoryResources GPlatformCoreEngineRuntime
    )
    target_compile_options(GPlatformEngineResourceGovernanceTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    foreach(_memory_governance_case IN ITEMS unit integration concurrency cross-category-concurrency reserved-quota-recovery snapshot-consistency-concurrency concurrent-limit-mutation reservation-lifecycle rejection-accounting protected-quota-boundaries protected-quota-contention categorized-allocation-contention concurrent-diagnostics-accounting stress recovery security)
        add_test(NAME GPlatform.MemoryGovernance.${_memory_governance_case}
            COMMAND GPlatformEngineResourceGovernanceTests ${_memory_governance_case})
    endforeach()
    set_tests_properties(
        GPlatform.MemoryGovernance.unit
        GPlatform.MemoryGovernance.integration
        GPlatform.MemoryGovernance.concurrency
        GPlatform.MemoryGovernance.stress
        GPlatform.MemoryGovernance.recovery
        GPlatform.MemoryGovernance.security
        PROPERTIES LABELS "memory;governance;integration;concurrency" TIMEOUT 180
    )

    add_executable(GPlatformWorldResourceOwnershipTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/MemoryResources/Tests/Integration/WorldResourceOwnershipTests.cpp
    )
    target_compile_options(GPlatformWorldResourceOwnershipTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformWorldResourceOwnershipTests PRIVATE GPlatformRuntime GPlatformLevel1MemoryResources)
    add_test(NAME GPlatform.WorldResourceOwnership COMMAND GPlatformWorldResourceOwnershipTests)
    set_tests_properties(GPlatform.WorldResourceOwnership PROPERTIES LABELS "world;resources;lifecycle" TIMEOUT 60)

add_test(NAME GPlatform.MemoryPackageInstall
        COMMAND ${CMAKE_COMMAND}
            -DGPLATFORM_SOURCE_DIR=${PROJECT_SOURCE_DIR}
            -DGPLATFORM_BINARY_DIR=${PROJECT_BINARY_DIR}
            -DGPLATFORM_TEST_BINARY_DIR=${PROJECT_BINARY_DIR}/MemoryPackageInstall
            -DGPLATFORM_GENERATOR=${CMAKE_GENERATOR}
            -DGPLATFORM_GENERATOR_PLATFORM=${CMAKE_GENERATOR_PLATFORM}
            -DGPLATFORM_GENERATOR_TOOLSET=${CMAKE_GENERATOR_TOOLSET}
            -DGPLATFORM_CONFIG=$<CONFIG>
            -P ${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/MemoryResources/Tests/PackageInstall/RunPackageInstallTest.cmake
    )
    set_tests_properties(GPlatform.MemoryPackageInstall PROPERTIES
        LABELS "memory;package;install;integration" TIMEOUT 180)

    
