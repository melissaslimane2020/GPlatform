#include "Engine/Threading/ThreadPool.hpp"
#include <cassert>
#include <stdexcept>
int main(){
 Engine::ThreadPool pool(3);auto failed=pool.submit([]{throw std::runtime_error("expected");});bool caught=false;try{failed.get();}catch(const std::runtime_error&){caught=true;}assert(caught);
 auto recovered=pool.submit(Engine::TaskPriority::High,[]{return 42;});assert(recovered.get()==42);
 pool.shutdown();assert(pool.stats().completed==2);
}