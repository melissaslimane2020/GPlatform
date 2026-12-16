#include "Engine/Threading/ThreadPool.hpp"
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <future>
#include <iostream>
#include <thread>
#include <vector>
int main(int argc,char** argv) {
 const int duration_seconds=argc>1?std::max(1,std::atoi(argv[1])):10;
 constexpr int producers=4,batch_size=64;
 Engine::ThreadPool pool(4);
 std::atomic<std::uint64_t> executed{0};
 const auto start=std::chrono::steady_clock::now();
 const auto deadline=start+std::chrono::seconds(duration_seconds);
 std::vector<std::thread> submitters;
 for(int p=0;p<producers;++p)submitters.emplace_back([&]{
  while(std::chrono::steady_clock::now()<deadline) {
   std::vector<std::future<void>> batch;
   batch.reserve(batch_size);
   for(int i=0;i<batch_size;++i)
    batch.push_back(pool.submit([&]{executed.fetch_add(1,std::memory_order_relaxed);}));
   for(auto& future:batch)future.get();
  }
 });
 for(auto& submitter:submitters)submitter.join();
 pool.shutdown();
 const auto elapsed=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count();
 const auto stats=pool.stats();
 assert(stats.submitted==executed.load(std::memory_order_relaxed));
 assert(stats.completed==stats.submitted&&stats.queued==0&&stats.active==0);
 assert(stats.submitted>0);
 std::cout<<"duration_ms,producers,workers,completed,elapsed_ms\n"
          <<duration_seconds*1000<<','<<producers<<",4,"<<stats.completed<<','<<elapsed<<'\n';
}