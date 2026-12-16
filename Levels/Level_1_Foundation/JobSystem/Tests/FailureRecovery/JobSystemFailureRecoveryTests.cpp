#include "GPlatform/Core/JobSystem.hpp"
#include <atomic>
#include <stdexcept>
int main(){using namespace GPlatform::Core;JobSystem jobs;if(!jobs.Start(1))return 1;std::atomic<int> failures{0};jobs.SetFailureHandler([&](const JobFailure&f){if(f.exception)++failures;});auto bad=jobs.Submit([]{throw std::runtime_error("expected");});bool caught=false;try{bad.get();}catch(const std::runtime_error&){caught=true;}auto good=jobs.Submit([]{return 19;});bool ok=caught&&good.get()==19&&failures==1&&jobs.FailureCount()==1;jobs.Shutdown();return ok?0:2;}