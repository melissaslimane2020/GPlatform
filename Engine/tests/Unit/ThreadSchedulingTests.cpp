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

 // Nested work is pushed to the submitting worker's deque and consumed FIFO.
 Engine::ThreadPool local(1);std::vector<int> order;std::vector<std::future<void>> children;
 auto parent=local.submit([&]{
  for(int i=1;i<=3;++i)children.push_back(local.submit([&,i]{order.push_back(i);}));
 });
 parent.get();for(auto& child:children)child.get();
 assert((order==std::vector<int>{1,2,3}));
 local.shutdown();
 // A one-worker parent can wait for a child by executing queued work itself.
 Engine::ThreadPool helping(1);
 auto nested_wait=helping.submit([&]{
  auto child=helping.submit([]{return 41;});
  return helping.wait_and_help(child)+1;
 });
 assert(nested_wait.get()==42);
 helping.shutdown();

 // Cancellation before start completes the future with TaskCancelled.
 Engine::ThreadPool cancellation_pool(1);
 std::promise<void> cancellation_entered,cancellation_release;
 auto cancellation_gate=cancellation_release.get_future().share();
 auto cancellation_blocker=cancellation_pool.submit([&]{cancellation_entered.set_value();cancellation_gate.wait();});
 cancellation_entered.get_future().wait();
 std::atomic<bool> cancelled_callable_ran{false};
 auto cancelled=cancellation_pool.submit_cancellable([&](Engine::CancellationToken){cancelled_callable_ran.store(true);return 99;});
 cancelled.cancel();
 cancellation_release.set_value();
 cancellation_blocker.get();
 bool cancellation_observed=false;
 try{(void)cancelled.future.get();}catch(const Engine::TaskCancelled&){cancellation_observed=true;}
 assert(cancellation_observed&&cancelled.cancellation_requested());
 assert(!cancelled_callable_ran.load());

 // Running tasks are cancelled cooperatively through their token.
 std::promise<void> running_entered;
 auto running=cancellation_pool.submit_cancellable([&](Engine::CancellationToken token){
  running_entered.set_value();
  while(!token.stop_requested())std::this_thread::yield();
  return 7;
 });
 running_entered.get_future().wait();
 running.cancel();
 assert(cancellation_pool.wait_and_help(running.future)==7);
 cancellation_pool.shutdown();

 // An aged background task must not starve behind a sustained high-priority
 // stream. Equal effective priorities are FIFO, including local work.
 Engine::ThreadPool fairness(1);
 std::promise<void> fairness_entered,fairness_release;
 auto fairness_gate=fairness_release.get_future().share();
 auto fairness_blocker=fairness.submit([&]{fairness_entered.set_value();fairness_gate.wait();});
 fairness_entered.get_future().wait();
 std::atomic<int> fairness_order{0},background_position{0};
 auto background=fairness.submit(Engine::TaskPriority::Background,[&]{background_position.store(++fairness_order,std::memory_order_release);});
 std::this_thread::sleep_for(std::chrono::milliseconds(520));
 std::vector<std::future<void>> high_tasks;
 for(int i=0;i<1000;++i)high_tasks.push_back(fairness.submit(Engine::TaskPriority::High,[&]{fairness_order.fetch_add(1,std::memory_order_relaxed);}));
 fairness_release.set_value();
 fairness_blocker.get();background.get();
 for(auto& task:high_tasks)task.get();
 assert(background_position.load(std::memory_order_acquire)==1);
 fairness.shutdown();

}