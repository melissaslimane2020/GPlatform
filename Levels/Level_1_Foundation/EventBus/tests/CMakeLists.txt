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
)
    add_executable(${test_name} ${test_name}.cpp)
    target_link_libraries(${test_name} PRIVATE GPlatform::Events)
    target_compile_features(${test_name} PRIVATE cxx_std_20)
    add_test(NAME GPlatform.Events.${test_name} COMMAND ${test_name})
endforeach()
