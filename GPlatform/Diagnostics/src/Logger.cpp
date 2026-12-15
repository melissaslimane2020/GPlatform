
#include <sstream>
#include <ctime>
#include "GPlatform/Diagnostics/Core/DiagnosticsApi.hpp"
#include <iostream>
#include <iomanip>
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
Logger::Logger(DiagnosticsConfig c):config_(c){config_.queueCapacity=std::max<std::size_t>(1,c.queueCapacity);filter_.minimum=c.minimumSeverity;}
Logger::~Logger(){Stop();}
DiagnosticResult<void>Logger::AddSink(std::shared_ptr<ILogSink>s){if(!s)return{DiagnosticError::InvalidArgument,"null sink"};std::lock_guard l(mutex_);if(running_)return{DiagnosticError::AlreadyInitialized,"add sinks before Start"};sinks_.push_back(std::move(s));return{};}
DiagnosticResult<void>Logger::Start(){std::lock_guard l(mutex_);if(running_)return{};stopping_=false;running_=true;worker_=std::thread(&Logger::Worker,this);return{};}
DiagnosticResult<void>Logger::Stop(){{std::lock_guard l(mutex_);if(!running_)return{};stopping_=true;}ready_.notify_all();space_.notify_all();if(worker_.joinable())worker_.join();std::lock_guard l(mutex_);running_=false;return{};}
DiagnosticResult<void>Logger::Flush(){std::unique_lock l(mutex_);if(running_)space_.wait(l,[&]{return queue_.empty()&&written_.load()+writeErrors_.load()>=accepted_.load();});auto sinks=sinks_;l.unlock();for(auto&s:sinks){auto r=s->Flush();if(!r)return r;}return{};}
bool Logger::Log(LogRecord r){std::unique_lock l(mutex_);if(!filter_.Accepts(r)){filtered_++;return false;}if(!running_||stopping_){dropped_++;return false;}if(queue_.size()>=config_.queueCapacity){if(config_.blockOnOverflow)space_.wait(l,[&]{return queue_.size()<config_.queueCapacity||stopping_;});else{dropped_++;return false;}}if(stopping_){dropped_++;return false;}r.sequence=++sequence_;if(config_.redactSecrets)LogRedactor::Redact(r);queue_.push(std::move(r));accepted_++;l.unlock();ready_.notify_one();return true;}
bool Logger::Log(DiagnosticSeverity s,std::string c,std::string m){LogRecord r;r.severity=s;r.category=std::move(c);r.message=std::move(m);return Log(std::move(r));}
void Logger::SetFilter(LogFilter f){std::lock_guard l(mutex_);filter_=std::move(f);}
LogStatistics Logger::Statistics()const{std::lock_guard l(mutex_);return{accepted_.load(),written_.load(),dropped_.load(),filtered_.load(),writeErrors_.load(),queue_.size()};}
void Logger::Worker(){for(;;){LogRecord r;std::vector<std::shared_ptr<ILogSink>>ss;{std::unique_lock l(mutex_);ready_.wait(l,[&]{return stopping_||!queue_.empty();});if(queue_.empty()&&stopping_)break;r=std::move(queue_.front());queue_.pop();ss=sinks_;}space_.notify_all();bool ok=true;for(auto&s:ss)if(!s->Write(r))ok=false;if(ok)written_++;else writeErrors_++;space_.notify_all();}for(auto&s:sinks_)s->Flush();}
std::string LogRedactor::Redact(std::string_view input){std::string s(input);for(auto key:{"password=","token=","secret=","api_key=","authorization="}){std::size_t p=0;while((p=s.find(key,p))!=std::string::npos){auto b=p+std::char_traits<char>::length(key),e=s.find_first_of(" &;,",b);if(e==std::string::npos)e=s.size();s.replace(b,e-b,"[REDACTED]");p=b+10;}}return s;}
void LogRedactor::Redact(LogRecord&r){r.message=Redact(r.message);for(auto&f:r.fields)if(auto*v=std::get_if<std::string>(&f.value))if(f.key.find("secret")!=std::string::npos||f.key.find("password")!=std::string::npos||f.key.find("token")!=std::string::npos)*v="[REDACTED]";}
DiagnosticResult<void>ConsoleSink::Write(const LogRecord&r){std::clog<<Format(r)<<'\n';return{};}DiagnosticResult<void>ConsoleSink::Flush(){std::clog.flush();return{};}
DiagnosticResult<void>FileSink::Write(const LogRecord&r){std::lock_guard l(mutex_);if(!stream_)return{DiagnosticError::IoFailure,"file sink is not open"};stream_<<Format(r)<<'\n';return stream_?DiagnosticResult<void>{}:DiagnosticResult<void>{DiagnosticError::IoFailure,"file write failed"};}
FileSink::FileSink(std::filesystem::path p):path_(std::move(p)){std::error_code ec;if(!path_.parent_path().empty())std::filesystem::create_directories(path_.parent_path(),ec);stream_.open(path_,std::ios::app);}
DiagnosticResult<void>FileSink::Flush(){std::lock_guard l(mutex_);stream_.flush();return stream_?DiagnosticResult<void>{}:DiagnosticResult<void>{DiagnosticError::IoFailure,"file flush failed"};}
RotatingFileSink::RotatingFileSink(std::filesystem::path p,LogRotationPolicy policy):FileSink(std::move(p)),policy_(policy){}
DiagnosticResult<void>RotatingFileSink::Write(const LogRecord&r){std::lock_guard l(mutex_);auto line=Format(r)+"\n";std::error_code ec;auto size=std::filesystem::exists(path_,ec)?std::filesystem::file_size(path_,ec):0;if(size+line.size()>policy_.maxBytes){stream_.close();for(std::size_t i=policy_.maxFiles;i>0;--i){auto from=path_;from+="."+std::to_string(i-1);auto to=path_;to+="."+std::to_string(i);if(i==policy_.maxFiles)std::filesystem::remove(to,ec);if(std::filesystem::exists(from,ec))std::filesystem::rename(from,to,ec);}if(std::filesystem::exists(path_,ec)){auto to=path_;to+=".1";std::filesystem::rename(path_,to,ec);}stream_.open(path_,std::ios::trunc);}if(!stream_)return{DiagnosticError::IoFailure,"cannot rotate log file"};stream_<<line;return stream_?DiagnosticResult<void>{}:DiagnosticResult<void>{DiagnosticError::IoFailure,"rotating write failed"};}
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
