#include "GPlatform/Diagnostics/Core/DiagnosticsApi.hpp"
#include <cstdlib>
#include <exception>
#include <sstream>
#include <stdexcept>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#endif
namespace GPlatform::Diagnostics {
DiagnosticsService& DiagnosticsService::Instance(){static DiagnosticsService service;return service;}
DiagnosticResult<void> DiagnosticsService::Initialize(DiagnosticsConfig config){
 std::lock_guard lock(mutex_);if(initialized_)return{};
 logger_=std::make_unique<Logger>(config);
 auto sink=logger_->AddSink(std::make_shared<ConsoleSink>());if(!sink){logger_.reset();return sink;}
 auto started=logger_->Start();if(!started){logger_.reset();return started;}
 initialized_=true;return{};
}
DiagnosticResult<void> DiagnosticsService::Shutdown(){
 std::unique_ptr<Logger> logger;{std::lock_guard lock(mutex_);if(!initialized_)return{};logger=std::move(logger_);initialized_=false;}
 return logger->Stop();
}
bool DiagnosticsService::IsInitialized()const{std::lock_guard lock(mutex_);return initialized_;}
Logger& DiagnosticsService::Logs(){std::lock_guard lock(mutex_);if(!logger_)throw std::logic_error("DiagnosticsService must be initialized");return *logger_;}
}
