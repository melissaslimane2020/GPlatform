#include "Engine/Tasks/RealTimeTaskScheduler.hpp"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>
#include <vector>
int main(int argc,char** argv){
 using namespace std::chrono_literals;const int count=argc>1?std::atoi(argv[1]):100000;
 Engine::RealTimeTaskScheduler scheduler(std::max(1u,std::thread::hardware_concurrency()));
 Engine::RealTimeTaskOptions options;options.relative_deadline=30s;options.execution_budget=10s;
 std::vector<std::future<Engine::RealTimeTaskResult>> futures;futures.reserve(count);const auto start=std::chrono::steady_clock::now();
 for(int i=0;i<count;++i)futures.push_back(scheduler.submit(options,[]{}));
 for(auto& f:futures)(void)f.get();
 const auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();const auto stats=scheduler.stats();
 assert(stats.completed==static_cast<std::uint64_t>(count));
 std::cout<<"tasks,elapsed_ns,tasks_per_second,deadline_misses,budget_overruns\n"<<count<<','<<ns<<','<<(ns?static_cast<double>(count)*1e9/ns:0)<<','<<stats.deadline_misses<<','<<stats.budget_overruns<<'\n';
}