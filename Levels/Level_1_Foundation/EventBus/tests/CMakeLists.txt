if(GPLATFORM_EVENTS_BUILD_TESTS)
    foreach(test_name IN ITEMS
        EventBusFacadeCompatibilityTests
        EventMetricsTests
        EventCoreTests
        EventMiddlewarePipelineTests
        EventHistoryTests
        EventRoutingContractTests
        EventBusRouteTests
        EventFailureRecoveryTests
        EventQueueTests
        EventRetrySchedulerTests
        EventRetrySchedulerShutdownRaceTests
        EventRetryPolicyValidationTests
        EventDeliveryExecutorTests
        EventDeliveryExecutorShutdownRaceTests
        EventJournalTests
        EventJournalLifecycleIntegrationTests
        EventJournalDeterministicRoundTripPropertyTests
        EventJournalRewriteAppendCyclePropertyTests
        EventJournalBackupContractTests
        EventJournalBackupRestoreAppendCycleTests
        EventJournalRepeatedRestoreIdempotencyTests
        EventJournalBackupFailureRecoveryTests
        EventJournalBackupAfterRewriteTests
        EventJournalCorruptHeaderTests
        EventJournalOversizedRecordHeaderTests
        EventJournalAppendTypeBoundaryTests
        EventJournalGoldenFormatTests
        EventJournalMultiRecordBinaryGoldenTests
        EventJournalAppendSequencePublicationTests
        EventJournalAppendBinaryPayloadBoundaryTests
        EventJournalAppendMaximumPayloadBoundaryTests
        EventJournalAppendPreflightFailureTests
        EventJournalAppendPostOpenPathTypeChangeTests
        EventJournalAppendPayloadLimitTests
        EventJournalAppendExternalBackingLossTests
        EventJournalAppendExternalTruncationGuardTests
        EventJournalChecksumCorruptionTests
        EventJournalMaintenanceTests
        EventJournalRewritePayloadLimitTests
        EventJournalRewriteValidationIsolationTests
        EventJournalRestoreRecoveryTests
        EventJournalRestoreRejectionTests
        EventJournalRestoreMissingSourceTests
        EventJournalRestoreSourceDisappearanceTests
        EventJournalRestoreSourceTypeTests
        EventJournalRestoreEmptySnapshotTests
        EventJournalCommittedCorruptionRecoveryMatrixTests
        EventJournalEmptySnapshotFailureRecoveryTests
        EventJournalReplayMaintenanceBarrierTests
        EventJournalTailTruncationMatrixTests
        EventJournalReplayControlTests
        EventJournalReplayFinalStopTests
        EventJournalReplayAppendIsolationTests
        EventJournalDurabilityUncertainRecoveryTests
        EventJournalReplayConcurrentAppendBarrierTests
        EventJournalConcurrentAppendStressTests
        EventJournalConcurrentReplaySerializationTests
        EventJournalConcurrentAppendFailureIsolationTests
        EventJournalConcurrentBackupAppendTests
        EventJournalConcurrentBackupPublicationTests
        EventJournalConcurrentUncertainAppendBarrierTests
        EventJournalRewriteConcurrentAppendBarrierTests
        EventJournalFaultInjectorExceptionTests
        EventJournalProcessLockOwnershipTests
        EventJournalReplayVisitorExceptionTests
        EventJournalReplayPeakBufferAccountingTests
        EventJournalReplayCorruptRecordMetricTests
        EventJournalReplayErrorStateTests
        EventJournalReplayMetricResetAfterRewriteTests
        EventJournalEmptyReplayContractTests
        EventJournalEmptyRewriteAppendTests
        EventJournalStorageMetricsLifecycleTests
        EventJournalStorageMetricsFailedAppendIsolationTests
        EventJournalStorageMetricsUncertainAppendTests
        EventJournalStorageMetricsModificationTimeTests
        EventJournalStorageMetricsRewriteRestoreTests
        EventJournalReplayPostOpenCorruptionTests
        EventJournalReplayPostOpenTailTruncationTests
        EventJournalReplayPostOpenHeaderValidationTests
        EventJournalReplayPostOpenOversizedPayloadTests
        EventJournalReplayPostOpenMissingFileTests
        EventJournalReplayPostOpenPathTypeChangeTests
        EventJournalReplayEarlyStopTests
        EventAuditStoreTests
        EventDeadLetterStoreTests
        EventSubscriptionLifecycleTests
        EventSecurityTests
        EventOutboxTests
        EventOutboxProcessLockOwnershipTests
        EventOutboxFailedRecoveryLockReleaseTests
        EventOutboxFailedRetryRecoveryLockReleaseTests
        EventOutboxRetryStateTests
        EventOutboxRetryStateCompactionTests
        EventOutboxRetryStateConcurrencyTests
        EventOutboxAckRetryRaceConcurrencyTests
        EventOutboxConcurrentExpirationRetryRaceTests
        EventOutboxConcurrentAppendIdempotencyTests
        EventOutboxImmutableEnvelopeConflictTests
        EventOutboxRetryAttemptLimitTests
        EventOutboxReplayContractTests
        EventOutboxValidationTests
        EventOutboxMaintenanceMetricsTests
        EventCheckpointStoreTests
        EventDurabilityTests
        DistributedEventTests
        DistributedEventEnvelopeValidationTests
        DistributedEventAcknowledgementPropertyTests
        DistributedReliabilityTests
        DistributedOutboxRetryWorkerTests
        DistributedOutboxRetryWorkerValidationTests
        DistributedOutboxRetryWorkerAckDeadlineTests
        DistributedOutboxRetryWorkerDeadlineCancellationTests
        DistributedOutboxRetryWorkerInFlightAckRaceTests
        DistributedOutboxRetryWorkerRestartAfterSendTests
        DistributedOutboxConcurrentAcknowledgementTests
        DistributedOutboxSenderTests
        DistributedSecurityProviderTests
        TransactionalConsumerTests
        EventSchemaRegistryPersistenceTests
        EventBinaryPropertyTests
        PeerStateStorePersistenceTests
        PeerStateStoreIdentityWindowTests
        PeerStateStoreRetentionTests
        PeerStateStoreConcurrencyTests
        PeerStateStoreConcurrentCompactionTests
        PeerStateStoreCrossTopicConcurrencyTests
        PeerStateStoreCrossTopicConflictConcurrencyTests
        PeerStateStoreReceivedWatermarkConcurrencyTests
        PeerStateStoreConcurrentForgetPeerTests
        PeerStateStoreForgetPeerCommitRaceTests
        PeerStateStoreTopicCapacityTests
        PeerStateStorePeerCapacityTests
        PeerStateStorePeerCapacityConcurrencyTests
        PeerStateStoreConcurrentDuplicateCommitTests
        PeerStateStoreConcurrentReceivedIdempotencyTests
        PeerStateStoreConcurrentReceivedAckClassificationTests
    )
        add_executable(${test_name} ${test_name}.cpp)
        target_link_libraries(${test_name} PRIVATE GPlatform::Events)
        target_compile_features(${test_name} PRIVATE cxx_std_20)
        if(MSVC)
            target_compile_options(${test_name} PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
        else()
            target_compile_options(${test_name} PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
        endif()
        gplatform_events_apply_sanitizer(${test_name})
        add_test(NAME GPlatform.Events.${test_name} COMMAND ${test_name})
    endforeach()

    set_tests_properties(GPlatform.Events.EventJournalConcurrentAppendStressTests PROPERTIES
        LABELS "events;stress;concurrency"
        TIMEOUT 60
    )

    set_tests_properties(GPlatform.Events.EventJournalRewriteConcurrentAppendBarrierTests PROPERTIES
        LABELS "events;concurrency;failure-recovery"
        TIMEOUT 30
    )

    set_tests_properties(GPlatform.Events.EventOutboxRetryStateConcurrencyTests PROPERTIES
        LABELS "events;concurrency"
        TIMEOUT 60
    )
    set_tests_properties(GPlatform.Events.EventOutboxAckRetryRaceConcurrencyTests PROPERTIES
        LABELS "events;concurrency;failure-recovery"
        TIMEOUT 60
    )

    if(NOT WIN32)
        add_executable(DistributedTcpTransportTests DistributedTcpTransportTests.cpp)
        target_link_libraries(DistributedTcpTransportTests PRIVATE GPlatform::Events)
        target_compile_features(DistributedTcpTransportTests PRIVATE cxx_std_20)
        target_compile_options(DistributedTcpTransportTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
        gplatform_events_apply_sanitizer(DistributedTcpTransportTests)
        add_test(NAME GPlatform.Events.DistributedTcpTransportTests COMMAND DistributedTcpTransportTests)

        add_executable(EventJournalCrossProcessLockTests EventJournalCrossProcessLockTests.cpp)
        target_link_libraries(EventJournalCrossProcessLockTests PRIVATE GPlatform::Events)
        target_compile_features(EventJournalCrossProcessLockTests PRIVATE cxx_std_20)
        target_compile_options(EventJournalCrossProcessLockTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
        gplatform_events_apply_sanitizer(EventJournalCrossProcessLockTests)
        add_test(NAME GPlatform.Events.EventJournalCrossProcessLockTests COMMAND EventJournalCrossProcessLockTests)
        set_tests_properties(GPlatform.Events.EventJournalCrossProcessLockTests PROPERTIES
            LABELS "events;concurrency;failure-recovery"
            TIMEOUT 30
        )

        add_executable(EventJournalFailedRecoveryLockReleaseTests
            EventJournalFailedRecoveryLockReleaseTests.cpp)
        target_link_libraries(EventJournalFailedRecoveryLockReleaseTests PRIVATE GPlatform::Events)
        target_compile_features(EventJournalFailedRecoveryLockReleaseTests PRIVATE cxx_std_20)
        target_compile_options(EventJournalFailedRecoveryLockReleaseTests PRIVATE
            -Wall -Wextra -Wpedantic -UNDEBUG)
        gplatform_events_apply_sanitizer(EventJournalFailedRecoveryLockReleaseTests)
        add_test(NAME GPlatform.Events.EventJournalFailedRecoveryLockReleaseTests
            COMMAND EventJournalFailedRecoveryLockReleaseTests)
        set_tests_properties(GPlatform.Events.EventJournalFailedRecoveryLockReleaseTests PROPERTIES
            LABELS "events;failure-recovery;process;posix"
            TIMEOUT 30
        )

        add_executable(EventJournalCrashOwnerRecoveryTests EventJournalCrashOwnerRecoveryTests.cpp)
        target_link_libraries(EventJournalCrashOwnerRecoveryTests PRIVATE GPlatform::Events)
        target_compile_features(EventJournalCrashOwnerRecoveryTests PRIVATE cxx_std_20)
        target_compile_options(EventJournalCrashOwnerRecoveryTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
        gplatform_events_apply_sanitizer(EventJournalCrashOwnerRecoveryTests)
        add_test(NAME GPlatform.Events.EventJournalCrashOwnerRecoveryTests COMMAND EventJournalCrashOwnerRecoveryTests)
        set_tests_properties(GPlatform.Events.EventJournalCrashOwnerRecoveryTests PROPERTIES
            LABELS "events;concurrency;failure-recovery;process"
            TIMEOUT 30
        )
        add_executable(EventJournalCrashTailRecoveryTests EventJournalCrashTailRecoveryTests.cpp)
        target_link_libraries(EventJournalCrashTailRecoveryTests PRIVATE GPlatform::Events)
        target_compile_features(EventJournalCrashTailRecoveryTests PRIVATE cxx_std_20)
        target_compile_options(EventJournalCrashTailRecoveryTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
        gplatform_events_apply_sanitizer(EventJournalCrashTailRecoveryTests)
        add_test(NAME GPlatform.Events.EventJournalCrashTailRecoveryTests COMMAND EventJournalCrashTailRecoveryTests)
        set_tests_properties(GPlatform.Events.EventJournalCrashTailRecoveryTests PROPERTIES
            LABELS "events;failure-recovery;process"
            TIMEOUT 30
        )

    endif()

    add_executable(DistributedProcessIntegrationTests DistributedProcessIntegrationTests.cpp)
    target_link_libraries(DistributedProcessIntegrationTests PRIVATE GPlatform::Events)
    target_compile_features(DistributedProcessIntegrationTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(DistributedProcessIntegrationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(DistributedProcessIntegrationTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    gplatform_events_apply_sanitizer(DistributedProcessIntegrationTests)
    add_test(NAME GPlatform.Events.DistributedProcessIntegrationTests COMMAND DistributedProcessIntegrationTests)
endif()

if(GPLATFORM_EVENTS_BUILD_TESTS AND WIN32)
    # Verify that the Windows exclusive sidecar handle rejects a competing
    # process while the owner is alive, then permits reopening after release.
    add_executable(EventJournalWindowsCrossProcessLockTests
        EventJournalWindowsCrossProcessLockTests.cpp)
    target_link_libraries(EventJournalWindowsCrossProcessLockTests PRIVATE GPlatform::Events)
    target_compile_features(EventJournalWindowsCrossProcessLockTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(EventJournalWindowsCrossProcessLockTests PRIVATE
            /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(EventJournalWindowsCrossProcessLockTests PRIVATE
            -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    gplatform_events_apply_sanitizer(EventJournalWindowsCrossProcessLockTests)
    add_test(NAME GPlatform.Events.EventJournalWindowsCrossProcessLockTests
        COMMAND EventJournalWindowsCrossProcessLockTests)
    set_tests_properties(GPlatform.Events.EventJournalWindowsCrossProcessLockTests PROPERTIES
        LABELS "events;concurrency;failure-recovery;process;windows"
        TIMEOUT 45
    )

    # The POSIX crash tests above cannot exercise Windows process teardown.
    # Use a child process that exits without C++ destructors to verify that
    # Windows releases the journal lease and that startup repairs a torn tail.
    add_executable(EventJournalWindowsCrashRecoveryTests
        EventJournalWindowsCrashRecoveryTests.cpp)
    target_link_libraries(EventJournalWindowsCrashRecoveryTests PRIVATE GPlatform::Events)
    target_compile_features(EventJournalWindowsCrashRecoveryTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(EventJournalWindowsCrashRecoveryTests PRIVATE
            /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(EventJournalWindowsCrashRecoveryTests PRIVATE
            -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    gplatform_events_apply_sanitizer(EventJournalWindowsCrashRecoveryTests)
    add_test(NAME GPlatform.Events.EventJournalWindowsCrashRecoveryTests
        COMMAND EventJournalWindowsCrashRecoveryTests)
    set_tests_properties(GPlatform.Events.EventJournalWindowsCrashRecoveryTests PROPERTIES
        LABELS "events;failure-recovery;process;windows"
        TIMEOUT 45
    )

    # TerminateProcess bypasses all C++ cleanup and exercises kernel lock
    # release independently of the graceful ExitProcess crash simulation.
    add_executable(EventJournalWindowsForcedTerminationTests
        EventJournalWindowsForcedTerminationTests.cpp)
    target_link_libraries(EventJournalWindowsForcedTerminationTests PRIVATE GPlatform::Events)
    target_compile_features(EventJournalWindowsForcedTerminationTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(EventJournalWindowsForcedTerminationTests PRIVATE
            /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(EventJournalWindowsForcedTerminationTests PRIVATE
            -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    gplatform_events_apply_sanitizer(EventJournalWindowsForcedTerminationTests)
    add_test(NAME GPlatform.Events.EventJournalWindowsForcedTerminationTests
        COMMAND EventJournalWindowsForcedTerminationTests)
    set_tests_properties(GPlatform.Events.EventJournalWindowsForcedTerminationTests PROPERTIES
        LABELS "events;failure-recovery;process;windows"
        TIMEOUT 60
    )

    # A constructor that rejects committed-header corruption must release
    # its process lease so a corrected journal can be reopened immediately.
    add_executable(EventJournalWindowsFailedRecoveryLockReleaseTests
        EventJournalWindowsFailedRecoveryLockReleaseTests.cpp)
    target_link_libraries(EventJournalWindowsFailedRecoveryLockReleaseTests PRIVATE GPlatform::Events)
    target_compile_features(EventJournalWindowsFailedRecoveryLockReleaseTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(EventJournalWindowsFailedRecoveryLockReleaseTests PRIVATE
            /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(EventJournalWindowsFailedRecoveryLockReleaseTests PRIVATE
            -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    gplatform_events_apply_sanitizer(EventJournalWindowsFailedRecoveryLockReleaseTests)
    add_test(NAME GPlatform.Events.EventJournalWindowsFailedRecoveryLockReleaseTests COMMAND EventJournalWindowsFailedRecoveryLockReleaseTests)
    set_tests_properties(GPlatform.Events.EventJournalWindowsFailedRecoveryLockReleaseTests PROPERTIES
        LABELS "events;failure-recovery;process;windows"
        TIMEOUT 30
    )

    # A clean journal must remain byte-for-byte intact after forced owner
    # termination; recovery must release the process lease without repairing
    # or creating a tail backup for a file that needs no repair.
    add_executable(EventJournalWindowsCleanTerminationTests
        EventJournalWindowsCleanTerminationTests.cpp)
    target_link_libraries(EventJournalWindowsCleanTerminationTests PRIVATE GPlatform::Events)
    target_compile_features(EventJournalWindowsCleanTerminationTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(EventJournalWindowsCleanTerminationTests PRIVATE
            /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(EventJournalWindowsCleanTerminationTests PRIVATE
            -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    gplatform_events_apply_sanitizer(EventJournalWindowsCleanTerminationTests)
    add_test(NAME GPlatform.Events.EventJournalWindowsCleanTerminationTests
        COMMAND EventJournalWindowsCleanTerminationTests)
    set_tests_properties(GPlatform.Events.EventJournalWindowsCleanTerminationTests PROPERTIES
        LABELS "events;failure-recovery;process;windows"
        TIMEOUT 60
    )
endif()

# Keep concurrency coverage in the regular suite, while also allowing it to be
# built alone as a stress profile when the full test suite is disabled.
if(GPLATFORM_EVENTS_BUILD_TESTS OR GPLATFORM_EVENTS_BUILD_STRESS_TESTS)
    add_executable(EventConcurrencyTests EventConcurrencyTests.cpp)
    target_link_libraries(EventConcurrencyTests PRIVATE GPlatform::Events)
    target_compile_features(EventConcurrencyTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(EventConcurrencyTests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(EventConcurrencyTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    gplatform_events_apply_sanitizer(EventConcurrencyTests)
    add_test(NAME GPlatform.Events.EventConcurrency COMMAND EventConcurrencyTests)
    if(GPLATFORM_EVENTS_BUILD_STRESS_TESTS)
        set_tests_properties(GPlatform.Events.EventConcurrency PROPERTIES
            LABELS "events;stress;concurrency"
            TIMEOUT 180
        )
    else()
        set_tests_properties(GPlatform.Events.EventConcurrency PROPERTIES
            LABELS "events;concurrency"
            TIMEOUT 180
        )
    endif()
endif()

if(GPLATFORM_EVENTS_BUILD_FUZZERS)
    add_executable(EventBinaryFuzz EventBinaryFuzz.cpp)
    target_link_libraries(EventBinaryFuzz PRIVATE GPlatform::Events)
    target_compile_features(EventBinaryFuzz PRIVATE cxx_std_20)
    target_compile_options(EventBinaryFuzz PRIVATE
        -Wall -Wextra -Wpedantic
        -fsanitize=fuzzer,address
        -fno-omit-frame-pointer
    )
    target_link_options(EventBinaryFuzz PRIVATE -fsanitize=fuzzer,address)
endif()
