#include "Engine/Threading/ThreadPool.hpp"
#include <atomic>
#include <chrono>
#include <cassert>
#include <future>
#include <thread>
#include <stdexcept>
#include <vector>
int main(){
 Engine::ThreadPool pool(6);std::atomic<int> completed{0};std::vector<std::future<void>> futures;
 for(int p=0;p<8;++p)for(int i=0;i<2500;++i)futures.push_back(pool.submit([&]{completed.fetch_add(1,std::memory_order_relaxed);}));
 for(auto& f:futures)f.get();
 auto nested=pool.submit([&]{
  std::vector<std::future<int>> children;children.reserve(300);
  for(int i=0;i<300;++i)children.push_back(pool.submit([i]{return i*i;}));
  long long sum=0;for(auto& child:children)sum+=child.get();return sum;
 });
 long long expected=0;for(int i=0;i<300;++i)expected+=i*i;
 assert(nested.get()==expected);
 auto stats=pool.stats();assert(completed==20000);assert(stats.submitted==20301&&stats.completed==20301&&stats.queued==0&&stats.active==0);
 assert(stats.stolen>0&&stats.steal_attempts>=stats.stolen&&stats.failed_steals>0);
 // A worker can request shutdown without attempting to join itself. A later
 // external caller must still join every worker and complete shutdown.
 Engine::ThreadPool self_shutdown_pool(2);
 auto self_shutdown=self_shutdown_pool.submit([&]{self_shutdown_pool.shutdown();return 17;});
 assert(self_shutdown.get()==17);
 self_shutdown_pool.shutdown();
 assert(self_shutdown_pool.stats().completed==1);

 // Concurrent external shutdown callers must serialize joins. Accepted work
 // is drained exactly once before all callers return.
 Engine::ThreadPool concurrent_shutdown_pool(4);
 std::atomic<int> drained{0};
 std::vector<std::future<void>> pending;
 for(int i=0;i<2000;++i)pending.push_back(concurrent_shutdown_pool.submit([&]{drained.fetch_add(1,std::memory_order_relaxed);}));
 std::vector<std::thread> shutdown_callers;
 for(int i=0;i<4;++i)shutdown_callers.emplace_back([&]{concurrent_shutdown_pool.shutdown();});
 for(auto& caller:shutdown_callers)caller.join();
 for(auto& future:pending)future.get();
 auto shutdown_stats=concurrent_shutdown_pool.stats();
 assert(drained==2000);
 assert(shutdown_stats.submitted==2000&&shutdown_stats.completed==2000);
 assert(shutdown_stats.queued==0&&shutdown_stats.active==0);

 // Race submission against shutdown. Every submission accepted before the
 // stop transition must complete; submissions after it must be rejected.
 Engine::ThreadPool racing_pool(4);
 std::atomic<int> producers_ready{0},racing_executed{0};
 std::vector<std::vector<std::future<void>>> racing_futures(4);
 std::vector<std::thread> racing_producers;
 for(int p=0;p<4;++p)racing_producers.emplace_back([&,p]{
  for(int i=0;i<5000;++i) {
   try {
    racing_futures[p].push_back(racing_pool.submit([&]{racing_executed.fetch_add(1,std::memory_order_relaxed);}));
   } catch(const std::runtime_error&) { break; }
   if(i==100) {
    producers_ready.fetch_add(1,std::memory_order_release);
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
   }
  }
 });
 while(producers_ready.load(std::memory_order_acquire)!=4)std::this_thread::yield();
 racing_pool.shutdown();
 for(auto& producer:racing_producers)producer.join();
 for(auto& batch:racing_futures)for(auto& future:batch)future.get();
 const auto racing_stats=racing_pool.stats();
 assert(racing_executed==static_cast<int>(racing_stats.submitted));
 assert(racing_stats.completed==racing_stats.submitted&&racing_stats.queued==0&&racing_stats.active==0);

 // Every worker may wait for nested work at once. Helping waits must keep
 // the pool making progress rather than occupying all workers indefinitely.
 Engine::ThreadPool nested_pool(4);
 std::vector<std::future<int>> nested_parents;
 for(int parent=0;parent<4;++parent)nested_parents.push_back(nested_pool.submit([&,parent]{
  auto child=nested_pool.submit([parent]{return parent*10;});
  return nested_pool.wait_and_help(child)+1;
 }));
 for(int parent=0;parent<4;++parent)assert(nested_parents[parent].get()==parent*10+1);
 nested_pool.shutdown();

}