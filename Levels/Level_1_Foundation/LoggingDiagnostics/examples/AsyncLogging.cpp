#include "GPlatform/Diagnostics/Diagnostics.hpp"
#include <thread>
int main(){using namespace GPlatform::Diagnostics;Logger logger;logger.AddSink(std::make_shared<ConsoleSink>());logger.Start();std::vector<std::thread>workers;for(int t=0;t<4;++t)workers.emplace_back([&,t]{for(int i=0;i<250;++i)logger.Log(DiagnosticSeverity::Debug,"worker",std::to_string(t)+":"+std::to_string(i));});for(auto&t:workers)t.join();logger.Flush();logger.Stop();}
