#include "GPlatform/Diagnostics/Diagnostics.hpp"
#include <cassert>
using namespace GPlatform::Diagnostics;
struct SlowSink:ILogSink{DiagnosticResult<void>Write(const LogRecord&)override{std::this_thread::sleep_for(std::chrono::microseconds(100));return{};}DiagnosticResult<void>Flush()override{return{};}};
int main(){DiagnosticsConfig c;c.queueCapacity=8;Logger logger(c);logger.AddSink(std::make_shared<SlowSink>());logger.Start();for(int i=0;i<10000;++i)logger.Log(DiagnosticSeverity::Info,"stress","event");logger.Flush();auto stats=logger.Statistics();logger.Stop();assert(stats.accepted+stats.dropped==10000);assert(stats.dropped>0);}
