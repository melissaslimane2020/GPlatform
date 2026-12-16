#include "GPlatform/Core/JobSystem.hpp"
#include <atomic>
#include <future>
#include <vector>
int main(){using namespace GPlatform::Core;JobSystem jobs;if(!jobs.Start(4))return 1;std::atomic<unsigned long long> total{0};std::vector<std::future<void>> work;work.reserve(12000);for(int i=0;i<12000;++i)work.push_back(jobs.Submit([&]{total.fetch_add(1,std::memory_order_relaxed);}));for(auto&f:work)f.get();bool ok=total==12000&&jobs.PendingCount()==0;jobs.Shutdown();return ok?0:2;}