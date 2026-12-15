#include "Engine/Threading/ThreadPool.hpp"
#include <cassert>
#include <chrono>
#include <future>
#include <stdexcept>
#include <thread>
#include <vector>
int main(){
 Engine::ThreadPool pool(1);
 std::promise<void> entered,release;auto gate=release.get_future().share();
 auto blocker=pool.submit([&]{entered.set_value();gate.wait();});entered.get_future().wait();
 auto low=pool.submit(Engine::TaskPriority::Background,[]{return 1;});
 auto normal=pool.submit(Engine::TaskPriority::Normal,[]{return 2;});
 auto high=pool.submit(Engine::TaskPriority::High,[]{return 3;});
 release.set_value();blocker.get();assert(high.get()==3);assert(normal.get()==2);assert(low.get()==1);
 for(int i=0;i<100&&pool.stats().completed<4;++i)std::this_thread::sleep_for(std::chrono::milliseconds(1));
 auto s=pool.stats();assert(s.submitted==4&&s.completed==4&&s.queued==0);
 pool.shutdown();bool rejected=false;try{pool.submit([]{});}catch(const std::runtime_error&){rejected=true;}assert(rejected);

 // Nested work is pushed to the submitting worker's deque and consumed LIFO.
 Engine::ThreadPool local(1);std::vector<int> order;std::vector<std::future<void>> children;
 auto parent=local.submit([&]{
  for(int i=1;i<=3;++i)children.push_back(local.submit([&,i]{order.push_back(i);}));
 });
 parent.get();for(auto& child:children)child.get();
 assert((order==std::vector<int>{3,2,1}));
 local.shutdown();
}