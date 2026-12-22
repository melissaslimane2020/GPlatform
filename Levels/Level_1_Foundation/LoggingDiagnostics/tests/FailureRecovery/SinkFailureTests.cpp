#include "GPlatform/Diagnostics/Diagnostics.hpp"
#include <cassert>
using namespace GPlatform::Diagnostics;
struct BrokenSink:ILogSink{DiagnosticResult<void>Write(const LogRecord&)override{return{DiagnosticError::IoFailure,"simulated disk failure"};}DiagnosticResult<void>Flush()override{return{};}};
int main(){Logger logger;logger.AddSink(std::make_shared<BrokenSink>());logger.Start();assert(logger.Log(DiagnosticSeverity::Error,"failure","disk unavailable"));logger.Flush();auto s=logger.Statistics();logger.Stop();assert(s.writeErrors==1);}
