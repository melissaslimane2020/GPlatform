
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

Logger::Logger(DiagnosticsConfig c):config_(c){config_.queueCapacity=std::max<std::size_t>(1,c.queueCapacity);filter_.minimum=c.minimumSeverity;}
Logger::~Logger(){Stop();}
DiagnosticResult<void>Logger::AddSink(std::shared_ptr<ILogSink>s){if(!s)return{DiagnosticError::InvalidArgument,"null sink"};std::lock_guard l(mutex_);if(std::find(sinks_.begin(),sinks_.end(),s)!=sinks_.end())return{};sinks_.push_back(std::move(s));return{};}
DiagnosticResult<void>Logger::RemoveSink(const std::shared_ptr<ILogSink>&s){if(!s)return{DiagnosticError::InvalidArgument,"null sink"};std::lock_guard l(mutex_);const auto it=std::find(sinks_.begin(),sinks_.end(),s);if(it==sinks_.end())return{DiagnosticError::InvalidArgument,"sink is not registered"};sinks_.erase(it);return{};}
DiagnosticResult<void>Logger::Start(){std::lock_guard l(mutex_);if(running_)return{};stopping_=false;running_=true;worker_=std::thread(&Logger::Worker,this);return{};}
DiagnosticResult<void>Logger::Stop(){{std::lock_guard l(mutex_);if(!running_)return{};stopping_=true;}ready_.notify_all();space_.notify_all();if(worker_.joinable())worker_.join();std::lock_guard l(mutex_);running_=false;return{};}
DiagnosticResult<void>Logger::Flush(){std::unique_lock l(mutex_);if(running_)space_.wait(l,[&]{return queue_.empty()&&written_.load()+writeErrors_.load()>=accepted_.load();});auto sinks=sinks_;l.unlock();for(auto&s:sinks){try{auto result=s->Flush();if(!result)return result;}catch(const std::exception&e){return{DiagnosticError::Internal,e.what()};}catch(...){return{DiagnosticError::Internal,"sink Flush threw an unknown exception"};}}return{};}
bool Logger::Log(LogRecord r){std::unique_lock l(mutex_);if(!filter_.Accepts(r)){filtered_++;return false;}if(!running_||stopping_){dropped_++;return false;}if(queue_.size()>=config_.queueCapacity){if(config_.blockOnOverflow)space_.wait(l,[&]{return queue_.size()<config_.queueCapacity||stopping_;});else{dropped_++;return false;}}if(stopping_){dropped_++;return false;}r.sequence=++sequence_;if(config_.redactSecrets)LogRedactor::Redact(r);queue_.push(std::move(r));accepted_++;l.unlock();ready_.notify_one();return true;}
bool Logger::Log(DiagnosticSeverity s,std::string c,std::string m){LogRecord r;r.severity=s;r.category=std::move(c);r.message=std::move(m);return Log(std::move(r));}
void Logger::SetFilter(LogFilter f){std::lock_guard l(mutex_);filter_=std::move(f);}
LogStatistics Logger::Statistics()const{std::lock_guard l(mutex_);return{accepted_.load(),written_.load(),dropped_.load(),filtered_.load(),writeErrors_.load(),queue_.size(),config_.queueCapacity};}
void Logger::Worker(){for(;;){LogRecord r;std::vector<std::shared_ptr<ILogSink>>ss;{std::unique_lock l(mutex_);ready_.wait(l,[&]{return stopping_||!queue_.empty();});if(queue_.empty()&&stopping_)break;r=std::move(queue_.front());queue_.pop();ss=sinks_;}space_.notify_all();bool ok=true;for(auto&s:ss){try{if(!s->Write(r))ok=false;}catch(...){ok=false;}}if(ok)written_++;else writeErrors_++;space_.notify_all();}std::vector<std::shared_ptr<ILogSink>> sinks;{std::lock_guard l(mutex_);sinks=sinks_;}for(auto&s:sinks){try{(void)s->Flush();}catch(...){writeErrors_++;}}}
std::string LogRedactor::Redact(std::string_view input){std::string s(input);for(auto key:{"password=","token=","secret=","api_key=","authorization="}){std::size_t p=0;while((p=s.find(key,p))!=std::string::npos){auto b=p+std::char_traits<char>::length(key),e=s.find_first_of(" &;,",b);if(e==std::string::npos)e=s.size();s.replace(b,e-b,"[REDACTED]");p=b+10;}}return s;}
void LogRedactor::Redact(LogRecord&r){r.message=Redact(r.message);for(auto&f:r.fields){const bool sensitive=f.key.find("secret")!=std::string::npos||f.key.find("password")!=std::string::npos||f.key.find("token")!=std::string::npos||f.key.find("api_key")!=std::string::npos||f.key.find("authorization")!=std::string::npos;if(sensitive)f.value=std::string("[REDACTED]");else if(auto*v=std::get_if<std::string>(&f.value))*v=Redact(*v);}}
}
