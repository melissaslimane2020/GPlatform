#include "Engine/Threading/ThreadPool.hpp"
#include <cassert>
#include <stdexcept>
int main(){
 Engine::ThreadPool pool(3);auto failed=pool.submit([]{throw std::runtime_error("expected");});bool caught=false;try{failed.get();}catch(const std::runtime_error&){caught=true;}assert(caught);
 auto recovered=pool.submit(Engine::TaskPriority::High,[]{return 42;});assert(recovered.get()==42);
 Engine::TaskOptions retry;retry.max_retries=2;int attempts=0;
 auto recovered_after_transient=pool.submit_with_options(retry,[&]{if(attempts++<2)throw std::runtime_error("transient");return 84;});
 assert(recovered_after_transient.get()==84&&attempts==3);
 Engine::TaskOptions exhausted;exhausted.max_retries=1;
 auto permanent=pool.submit_with_options(exhausted,[]{throw std::runtime_error("permanent");return 0;});
 bool permanent_failed=false;try{(void)permanent.get();}catch(const std::runtime_error&){permanent_failed=true;}
 assert(permanent_failed);
 auto after_failure=pool.submit([]{return 126;});assert(after_failure.get()==126);
 const auto stats=pool.stats();assert(stats.retries==3&&stats.failed==2&&stats.queued==0&&stats.active==0);
 pool.shutdown();
}