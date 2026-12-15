#include "Engine/Events/AdvancedEventBus.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <iostream>
struct StressEvent{std::uint64_t value;};
int main(int argc,char** argv){const int count=argc>1?std::atoi(argv[1]):100000;Engine::AdvancedEventBus bus(static_cast<std::size_t>(count)+1,Engine::BackpressurePolicy::Reject);std::atomic<std::uint64_t> seen{0};bus.subscribe<StressEvent>([&](const auto&){seen.fetch_add(1,std::memory_order_relaxed);});assert(bus.start());const auto begin=std::chrono::steady_clock::now();for(int i=0;i<count;++i)assert(bus.post(StressEvent{static_cast<std::uint64_t>(i)}));bus.stop();const auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-begin).count();assert(seen==static_cast<std::uint64_t>(count));std::cout<<"events,elapsed_ns,events_per_second,delivered,dropped\n"<<count<<','<<ns<<','<<(ns?static_cast<double>(count)*1e9/ns:0)<<','<<bus.stats().delivered<<','<<bus.stats().dropped<<'\n';}