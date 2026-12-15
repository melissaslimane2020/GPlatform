#include "Engine/Engine.hpp"
#include <atomic>
#include <cassert>
#include <thread>
#include <vector>
int main(){Engine::HeapAllocator heap;Engine::TrackingAllocator tracked(heap);std::atomic_int errors{};std::vector<std::thread> threads;for(int t=0;t<8;++t)threads.emplace_back([&]{for(int i=0;i<2000;++i){auto p=tracked.allocate(32+(i%32),alignof(std::max_align_t));if(!p){++errors;continue;}static_cast<std::byte*>(p)[0]=std::byte{0x7};tracked.deallocate(p);}});for(auto& t:threads)t.join();assert(errors==0&&tracked.live_allocations()==0);Engine::BudgetAllocator budget(heap,1024);threads.clear();for(int t=0;t<8;++t)threads.emplace_back([&]{for(int i=0;i<1000;++i){auto p=budget.allocate(32);if(p)budget.deallocate(p);}});for(auto& t:threads)t.join();assert(budget.live_bytes()==0&&budget.live_allocations()==0&&budget.peak_bytes()<=1024);Engine::Metrics metrics;threads.clear();for(int t=0;t<8;++t)threads.emplace_back([&]{for(int i=0;i<10000;++i)metrics.increment("concurrent");});for(auto& t:threads)t.join();assert(metrics.value("concurrent")==80000);}
