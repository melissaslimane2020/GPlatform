#include "Engine/Threading/ThreadPool.hpp"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>
#include <vector>
int main(int argc,char** argv){
 const int n=argc>1?std::atoi(argv[1]):250000;
 constexpr int producers=8;
 Engine::ThreadPool pool(std::max(2u,std::thread::hardware_concurrency()));
 std::atomic<int> done{0};
 std::vector<std::vector<std::future<void>>> futures(producers);
 for(auto& batch:futures)batch.reserve(static_cast<std::size_t>(n/producers+1));
 std::vector<std::thread> submitters;
 const auto start=std::chrono::steady_clock::now();
 for(int p=0;p<producers;++p)submitters.emplace_back([&,p]{
  for(int i=p;i<n;i+=producers){
   const auto priority=(i%16==0)?Engine::TaskPriority::High:((i%4==0)?Engine::TaskPriority::Background:Engine::TaskPriority::Normal);
   futures[p].push_back(pool.submit(priority,[&]{done.fetch_add(1,std::memory_order_relaxed);}));
  }
 });
 for(auto& producer:submitters)producer.join();
 for(auto& batch:futures)for(auto& future:batch)future.get();
 const auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();
 const auto stats=pool.stats();
 assert(done==n&&stats.submitted==static_cast<std::uint64_t>(n));
 assert(stats.completed==static_cast<std::uint64_t>(n)&&stats.queued==0&&stats.active==0);
 assert(stats.total_queue_wait_ns>0&&stats.max_queue_wait_ns>0&&stats.total_execution_ns>0&&stats.max_execution_ns>0);
 std::cout<<"tasks,producers,elapsed_ns,tasks_per_second,stolen,steal_attempts,failed_steals,total_queue_wait_ns,max_queue_wait_ns,total_execution_ns,max_execution_ns\n"
          <<n<<','<<producers<<','<<ns<<','<<(ns?static_cast<double>(n)*1e9/ns:0)
          <<','<<stats.stolen<<','<<stats.steal_attempts<<','<<stats.failed_steals<<','<<stats.total_queue_wait_ns<<','<<stats.max_queue_wait_ns<<','<<stats.total_execution_ns<<','<<stats.max_execution_ns<<'\n';
}