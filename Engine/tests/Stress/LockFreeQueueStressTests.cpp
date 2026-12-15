#include "Engine/Concurrency/LockFreeMpmcQueue.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <thread>
#include <vector>
int main(int argc,char** argv) {
 const std::uint64_t n=argc>1?std::strtoull(argv[1],nullptr,10):1000000;
 constexpr std::uint64_t producers=4,consumers=4;
 Engine::LockFreeMpmcQueue<std::uint64_t> queue(4096);
 auto seen=std::make_unique<std::atomic<std::uint8_t>[]>(n);
 for(std::uint64_t i=0;i<n;++i)seen[i].store(0,std::memory_order_relaxed);
 std::atomic<std::uint64_t> consumed{0},duplicates{0},invalid{0};
 std::vector<std::thread> threads;
 const auto start=std::chrono::steady_clock::now();
 for(std::uint64_t p=0;p<producers;++p)threads.emplace_back([&,p]{
  for(std::uint64_t value=p;value<n;value+=producers)
   while(!queue.try_enqueue(value))std::this_thread::yield();
 });
 for(std::uint64_t c=0;c<consumers;++c)threads.emplace_back([&]{
  std::uint64_t value{};
  while(consumed.load(std::memory_order_acquire)<n) {
   if(!queue.try_dequeue(value)){std::this_thread::yield();continue;}
   if(value>=n){invalid.fetch_add(1,std::memory_order_relaxed);consumed.fetch_add(1,std::memory_order_release);continue;}
   if(seen[value].fetch_add(1,std::memory_order_relaxed)!=0)
    duplicates.fetch_add(1,std::memory_order_relaxed);
   consumed.fetch_add(1,std::memory_order_release);
  }
 });
 for(auto& thread:threads)thread.join();
 for(std::uint64_t i=0;i<n;++i)assert(seen[i].load(std::memory_order_relaxed)==1);
 assert(consumed==n&&duplicates==0&&invalid==0);
 std::uint64_t remaining{};assert(!queue.try_dequeue(remaining));
 const auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();
 const double seconds=static_cast<double>(ns)/1.0e9;
 std::cout<<"items,producers,consumers,elapsed_ns,items_per_second\n"
          <<n<<','<<producers<<','<<consumers<<','<<ns<<','<<(seconds>0?static_cast<double>(n)/seconds:0.0)<<'\n';
}