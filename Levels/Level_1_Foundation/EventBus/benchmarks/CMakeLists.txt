function(gplatform_events_add_benchmark target source)
    add_executable(${target} ${source})
    target_link_libraries(${target} PRIVATE GPlatform::Events)
    target_compile_features(${target} PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /Zc:__cplusplus)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    gplatform_events_apply_sanitizer(${target})
endfunction()

gplatform_events_add_benchmark(GPlatformEventBusBenchmarks EventBusBenchmarks.cpp)
gplatform_events_add_benchmark(GPlatformOutboxAckBenchmarks EventOutboxAckBenchmarks.cpp)
gplatform_events_add_benchmark(GPlatformEventHistoryBenchmarks EventHistoryBenchmarks.cpp)
gplatform_events_add_benchmark(GPlatformEventBusTcpBenchmarks EventBusTcpBenchmarks.cpp)
gplatform_events_add_benchmark(GPlatformEventJournalBenchmarks EventJournalBenchmarks.cpp)
gplatform_events_add_benchmark(GPlatformOutboxRetryBenchmarks EventOutboxRetryBenchmarks.cpp)

if(WIN32)
    foreach(target IN ITEMS
        GPlatformEventBusBenchmarks
        GPlatformEventBusTcpBenchmarks
        GPlatformEventJournalBenchmarks
        GPlatformOutboxAckBenchmarks
        GPlatformOutboxRetryBenchmarks
    )
        target_link_libraries(${target} PRIVATE psapi)
    endforeach()
endif()
