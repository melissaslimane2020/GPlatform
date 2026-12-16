#include "Engine/Diagnostics/Logger.hpp"
#include <iostream>
namespace Engine {
Logger::Logger(std::function<void(const LogRecord&)> s):sink_(std::move(s)){if(!sink_)sink_=[](const LogRecord& r){std::clog<<"["<<static_cast<int>(r.level)<<"] ["<<r.category<<"] "<<r.message<<'\n';};}
void Logger::set_sink(std::function<void(const LogRecord&)> s){std::lock_guard lock(mutex_);sink_=std::move(s);}
void Logger::write(LogLevel l,std::string_view c,std::string_view m)const{std::function<void(const LogRecord&)> f;{std::lock_guard lock(mutex_);f=sink_;}if(f)f({l,std::string(c),std::string(m)});}
}
