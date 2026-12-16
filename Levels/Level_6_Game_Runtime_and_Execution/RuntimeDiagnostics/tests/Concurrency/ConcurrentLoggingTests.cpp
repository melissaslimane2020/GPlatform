#include "GPlatform/Diagnostics/Diagnostics.hpp"
#include <cassert>
#include <thread>
using namespace GPlatform::Diagnostics;
int main(){Logger logger;auto sink=std::make_shared<MemorySink>(20000);logger.AddSink(sink);logger.Start();std::vector<std::thread>threads;for(int t=0;t<8;++t)threads.emplace_back([&,t]{for(int i=0;i<500;++i)logger.Log(DiagnosticSeverity::Info,"concurrency",std::to_string(t)+":"+std::to_string(i));});for(auto&t:threads)t.join();logger.Flush();auto stats=logger.Statistics();logger.Stop();assert(stats.accepted==4000);assert(sink->Snapshot().size()==4000);}
