#pragma once
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
namespace Engine {
enum class LogLevel{Trace,Debug,Info,Warning,Error,Critical};struct LogRecord{LogLevel level;std::string category,message;};
class Logger{mutable std::mutex mutex_;std::function<void(const LogRecord&)> sink_;public:explicit Logger(std::function<void(const LogRecord&)> sink={});void set_sink(std::function<void(const LogRecord&)>);void write(LogLevel,std::string_view,std::string_view)const;};
}
