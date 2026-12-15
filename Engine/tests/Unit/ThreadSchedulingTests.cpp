#include "Engine/Threading/ThreadPool.hpp"
#include <cassert>
#include <chrono>
#include <future>
#include <stdexcept>
#include <thread>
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
}