option(GPLATFORM_EVENTS_BUILD_FUZZERS
    "Build Clang libFuzzer harnesses for binary event parsers and journal recovery"
    OFF)

foreach(test_name IN ITEMS
 EventBusFacadeCompatibilityTests
 EventMetricsTests
 EventCoreTests
 EventMiddlewarePipelineTests
 EventHistoryTests
 EventRoutingContractTests
 EventConcurrencyTests
 EventFailureRecoveryTests
 EventQueueTests
 EventRetrySchedulerTests
 EventDeliveryExecutorTests
 EventJournalTests
 EventAuditStoreTests
 EventDeadLetterStoreTests
 EventSubscriptionLifecycleTests
 EventSecurityTests
 EventOutboxTests
 EventCheckpointStoreTests
 EventDurabilityTests
 DistributedEventTests
 DistributedReliabilityTests
 DistributedOutboxRetryWorkerTests
 DistributedOutboxSenderTests
 DistributedSecurityProviderTests
 TransactionalConsumerTests
 EventSchemaRegistryPersistenceTests
 EventBinaryPropertyTests
)
 add_executable(${test_name} ${test_name}.cpp)
 target_link_libraries(${test_name} PRIVATE GPlatform::Events)
 target_compile_features(${test_name} PRIVATE cxx_std_20)
 if(MSVC)
  target_compile_options(${test_name} PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
 else()
  target_compile_options(${test_name} PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
 endif()
 add_test(NAME GPlatform.Events.${test_name} COMMAND ${test_name})
 if(GPLATFORM_EVENTS_BUILD_FUZZERS)
  target_link_options(${test_name} PRIVATE -fsanitize=address)
 endif()
endforeach()

if(NOT WIN32)
 add_executable(DistributedTcpTransportTests DistributedTcpTransportTests.cpp)
 target_link_libraries(DistributedTcpTransportTests PRIVATE GPlatform::Events)
 target_compile_features(DistributedTcpTransportTests PRIVATE cxx_std_20)
 target_compile_options(DistributedTcpTransportTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
 add_test(NAME GPlatform.Events.DistributedTcpTransportTests COMMAND DistributedTcpTransportTests)
 if(GPLATFORM_EVENTS_BUILD_FUZZERS)
  target_link_options(DistributedTcpTransportTests PRIVATE -fsanitize=address)
 endif()
endif()

add_executable(DistributedProcessIntegrationTests DistributedProcessIntegrationTests.cpp)
target_link_libraries(DistributedProcessIntegrationTests PRIVATE GPlatform::Events)
target_compile_features(DistributedProcessIntegrationTests PRIVATE cxx_std_20)
if(MSVC)
 target_compile_options(DistributedProcessIntegrationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
else()
 target_compile_options(DistributedProcessIntegrationTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
endif()
add_test(NAME GPlatform.Events.DistributedProcessIntegrationTests COMMAND DistributedProcessIntegrationTests)
if(GPLATFORM_EVENTS_BUILD_FUZZERS)
 target_link_options(DistributedProcessIntegrationTests PRIVATE -fsanitize=address)
endif()


if(GPLATFORM_EVENTS_BUILD_FUZZERS)
    if(MSVC OR NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR
            "GPLATFORM_EVENTS_BUILD_FUZZERS requires a Clang toolchain with libFuzzer support.")
    endif()

    target_compile_options(GPlatformLevel1EventBus PRIVATE
        -fsanitize=fuzzer-no-link,address
        -fno-omit-frame-pointer
    )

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
