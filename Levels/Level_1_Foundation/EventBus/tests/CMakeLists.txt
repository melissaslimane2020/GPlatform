foreach(test_name IN ITEMS
 EventCoreTests
 EventRoutingContractTests
 EventConcurrencyTests
 EventFailureRecoveryTests
 EventQueueTests
 EventRetrySchedulerTests
 EventDeliveryExecutorTests
 EventJournalTests
 EventDeadLetterStoreTests
 EventSubscriptionLifecycleTests
 EventSecurityTests
 EventOutboxTests
 EventCheckpointStoreTests
 EventDurabilityTests
 DistributedEventTests
 DistributedReliabilityTests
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
