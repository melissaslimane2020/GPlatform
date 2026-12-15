#include "Engine/Engine.hpp"
#include <atomic>
#include <cassert>
#include <vector>
int main(){Engine::ThreadPool pool(4);std::atomic_int completed{};std::vector<std::future<void>> futures;for(int i=0;i<10000;++i)futures.push_back(pool.submit([&]{completed.fetch_add(1,std::memory_order_relaxed);}));for(auto& f:futures)f.get();assert(completed==10000);Engine::TaskGraph graph;for(int i=0;i<200;++i){std::string id="task"+std::to_string(i);std::vector<std::string> deps;if(i)deps.push_back("task"+std::to_string(i-1));assert(graph.add(id,std::move(deps),[]{return Engine::Result<void>::success();}));}auto result=graph.execute(pool);assert(result&&result.value().size()==200);pool.shutdown();}
