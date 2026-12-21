foreach(test_name IN ITEMS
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
endforeach()

if(NOT WIN32)
 add_executable(DistributedTcpTransportTests DistributedTcpTransportTests.cpp)
 target_link_libraries(DistributedTcpTransportTests PRIVATE GPlatform::Events)
 target_compile_features(DistributedTcpTransportTests PRIVATE cxx_std_20)
 target_compile_options(DistributedTcpTransportTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
 add_test(NAME GPlatform.Events.DistributedTcpTransportTests COMMAND DistributedTcpTransportTests)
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
