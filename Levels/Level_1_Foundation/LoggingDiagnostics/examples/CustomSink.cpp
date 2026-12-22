#include "GPlatform/Diagnostics/Diagnostics.hpp"
struct CountingSink final:GPlatform::Diagnostics::ILogSink{std::atomic<unsigned>count{};GPlatform::Diagnostics::DiagnosticResult<void>Write(const GPlatform::Diagnostics::LogRecord&)override{++count;return{};}GPlatform::Diagnostics::DiagnosticResult<void>Flush()override{return{};}};
int main(){using namespace GPlatform::Diagnostics;Logger logger;auto sink=std::make_shared<CountingSink>();logger.AddSink(sink);logger.Start();logger.Log(DiagnosticSeverity::Info,"custom","hello");logger.Flush();logger.Stop();return sink->count==1?0:1;}
