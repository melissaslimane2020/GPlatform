
#include <sstream>
#include "GPlatform/Diagnostics/Core/DiagnosticsApi.hpp"
#include <iomanip>
namespace GPlatform::Diagnostics {
namespace{std::string Esc(std::string_view s){std::string o;for(char c:s){if(c=='"'||c=='\\')o+='\\';if(c=='\n'){o+="\\n";continue;}o+=c;}return o;}}
std::string JsonExporter::LogRecords(const std::vector<LogRecord>&v){std::ostringstream o;o<<"[";bool f=true;for(auto&r:v){if(!f)o<<",";f=false;o<<"{\"severity\":"<<static_cast<int>(r.severity)<<",\"category\":\""<<Esc(r.category)<<"\",\"message\":\""<<Esc(r.message)<<"\",\"sequence\":"<<r.sequence<<"}";}return o.str()+"]";}
std::string JsonExporter::Metrics(const MetricSnapshot&s){std::ostringstream o;o<<"{";bool f=true;for(auto&[n,v]:s.values){if(!f)o<<",";f=false;o<<"\""<<Esc(n)<<"\":"<<v;}return o.str()+"}";}
std::string CsvExporter::LogRecords(const std::vector<LogRecord>&v){std::ostringstream o;o<<"severity,category,message,sequence\n";for(auto&r:v)o<<static_cast<int>(r.severity)<<",\""<<Esc(r.category)<<"\",\""<<Esc(r.message)<<"\","<<r.sequence<<"\n";return o.str();}
std::string TraceExporter::ToChromeTrace(const std::vector<Span>&v){std::ostringstream o;o<<"{\"traceEvents\":[";bool f=true;for(auto&s:v){if(!s.IsEnded())continue;if(!f)o<<",";f=false;auto ts=std::chrono::duration<double,std::micro>(s.start.time_since_epoch()).count(),dur=std::chrono::duration<double,std::micro>(s.end-s.start).count();o<<"{\"name\":\""<<Esc(s.name)<<"\",\"cat\":\"gplatform\",\"ph\":\"X\",\"ts\":"<<ts<<",\"dur\":"<<dur<<",\"pid\":1,\"tid\":1}";}return o.str()+"]}";}
}
