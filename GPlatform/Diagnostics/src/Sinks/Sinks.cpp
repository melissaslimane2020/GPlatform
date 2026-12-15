#include "GPlatform/Diagnostics/Core/DiagnosticsApi.hpp"
#include <iostream>
#include <iomanip>
#include <sstream>
#include <ctime>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
namespace GPlatform::Diagnostics {
namespace{std::string Format(const LogRecord&r){auto t=std::chrono::system_clock::to_time_t(r.timestamp);std::tm tm{};
#if defined(_WIN32)
localtime_s(&tm,&t);
#else
localtime_r(&t,&tm);
#endif
const char*names[]={"TRACE","DEBUG","INFO","WARN","ERROR","CRITICAL","OFF"};std::ostringstream o;o<<std::put_time(&tm,"%FT%T")<<" ["<<names[static_cast<int>(r.severity)]<<"] ["<<r.category<<"] "<<r.message;return o.str();}}
DiagnosticResult<void>ConsoleSink::Write(const LogRecord&r){std::clog<<Format(r)<<'\n';return{};}DiagnosticResult<void>ConsoleSink::Flush(){std::clog.flush();return{};}
DiagnosticResult<void>FileSink::Write(const LogRecord&r){std::lock_guard l(mutex_);if(!stream_)return{DiagnosticError::IoFailure,"file sink is not open"};stream_<<Format(r)<<'\n';return stream_?DiagnosticResult<void>{}:DiagnosticResult<void>{DiagnosticError::IoFailure,"file write failed"};}
FileSink::FileSink(std::filesystem::path p):path_(std::move(p)){std::error_code ec;if(!path_.parent_path().empty())std::filesystem::create_directories(path_.parent_path(),ec);stream_.open(path_,std::ios::app);}
DiagnosticResult<void>FileSink::Flush(){std::lock_guard l(mutex_);stream_.flush();return stream_?DiagnosticResult<void>{}:DiagnosticResult<void>{DiagnosticError::IoFailure,"file flush failed"};}
RotatingFileSink::RotatingFileSink(std::filesystem::path p,LogRotationPolicy policy):FileSink(std::move(p)),policy_(policy){policy_.maxFiles=std::max<std::size_t>(1,policy_.maxFiles);policy_.maxBytes=std::max<std::uintmax_t>(1,policy_.maxBytes);}
DiagnosticResult<void>RotatingFileSink::Write(const LogRecord&r){
 std::lock_guard l(mutex_);const auto line=Format(r)+"\\n";std::error_code ec;
 auto size=std::filesystem::exists(path_,ec)?std::filesystem::file_size(path_,ec):0;
 if(size+line.size()>policy_.maxBytes){
  stream_.flush();stream_.close();
  for(std::size_t i=policy_.maxFiles;i>1;--i){auto from=path_;from+="."+std::to_string(i-1);auto to=path_;to+="."+std::to_string(i);std::filesystem::remove(to,ec);ec.clear();if(std::filesystem::exists(from,ec)){std::filesystem::rename(from,to,ec);if(ec)return{DiagnosticError::IoFailure,"cannot rotate archive: "+ec.message()};}}
  auto first=path_;first+=".1";std::filesystem::remove(first,ec);ec.clear();
  if(std::filesystem::exists(path_,ec)){std::filesystem::rename(path_,first,ec);if(ec)return{DiagnosticError::IoFailure,"cannot archive active log: "+ec.message()};}
  stream_.open(path_,std::ios::trunc);if(!stream_)return{DiagnosticError::IoFailure,"cannot reopen active log after rotation"};
 }
 stream_<<line;return stream_?DiagnosticResult<void>{}:DiagnosticResult<void>{DiagnosticError::IoFailure,"rotating write failed"};
}
DiagnosticResult<void>DebuggerSink::Write(const LogRecord&r){
#if defined(_WIN32)
auto s=Format(r)+"\n";OutputDebugStringA(s.c_str());
#else
std::clog<<Format(r)<<'\n';
#endif
return{};}DiagnosticResult<void>DebuggerSink::Flush(){return{};}
DiagnosticResult<void>MemorySink::Write(const LogRecord&r){std::lock_guard l(mutex_);if(records_.size()>=capacity_)records_.erase(records_.begin());records_.push_back(r);return{};}
std::vector<LogRecord>MemorySink::Snapshot()const{std::lock_guard l(mutex_);return records_;}void MemorySink::Clear(){std::lock_guard l(mutex_);records_.clear();}
}
