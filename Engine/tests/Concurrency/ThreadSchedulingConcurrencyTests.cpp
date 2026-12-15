#include "Engine/Threading/ThreadPool.hpp"
#include <atomic>
#include <cassert>
#include <future>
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
}