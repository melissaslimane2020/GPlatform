#include "GPlatform/Diagnostics/Core/DiagnosticsApi.hpp"
#include <cstdlib>
#include <stdexcept>
#include <sstream>
#include <exception>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#endif
namespace GPlatform::Diagnostics {
DiagnosticsService&DiagnosticsService::Instance(){static DiagnosticsService s;return s;}
DiagnosticResult<void>DiagnosticsService::Initialize(DiagnosticsConfig c){std::lock_guard l(mutex_);if(initialized_)return{};logger_=std::make_unique<Logger>(c);auto a=logger_->AddSink(std::make_shared<ConsoleSink>());if(!a)return a;auto r=logger_->Start();if(!r){logger_.reset();return r;}initialized_=true;return{};}
DiagnosticResult<void>DiagnosticsService::Shutdown(){std::unique_ptr<Logger>p;{std::lock_guard l(mutex_);if(!initialized_)return{};p=std::move(logger_);initialized_=false;}return p->Stop();}
bool DiagnosticsService::IsInitialized()const{std::lock_guard l(mutex_);return initialized_;}
Logger&DiagnosticsService::Logs(){std::lock_guard l(mutex_);if(!logger_)throw std::logic_error("DiagnosticsService must be initialized");return*logger_;}
DiagnosticResult<void>DiagnosticStorage::Ensure(){std::error_code ec;std::filesystem::create_directories(root_,ec);return ec?DiagnosticResult<void>{DiagnosticError::IoFailure,ec.message()}:DiagnosticResult<void>{};}
std::vector<std::filesystem::path>LogArchiveManager::FindArchives(const std::filesystem::path&d,std::string_view p){std::vector<std::filesystem::path>v;std::error_code ec;if(!std::filesystem::exists(d,ec))return v;for(auto&i:std::filesystem::directory_iterator(d,ec))if(!ec&&i.is_regular_file()&&i.path().filename().string().rfind(p,0)==0)v.push_back(i.path());std::sort(v.begin(),v.end());return v;}
DiagnosticResult<std::size_t>LogRetentionManager::Apply(const std::filesystem::path&d,std::string_view p,const LogRetentionPolicy&policy){auto v=LogArchiveManager::FindArchives(d,p);std::sort(v.begin(),v.end(),[](auto&a,auto&b){std::error_code x,y;return std::filesystem::last_write_time(a,x)>std::filesystem::last_write_time(b,y);});std::uintmax_t total=0;std::size_t removed=0;auto now=std::filesystem::file_time_type::clock::now();for(auto&f:v){std::error_code ec;auto n=std::filesystem::file_size(f,ec);if(ec)continue;bool old=(now-std::filesystem::last_write_time(f,ec))>policy.maxAge;if(old||total+n>policy.maxTotalBytes){std::filesystem::remove(f,ec);if(!ec)++removed;}else total+=n;}return removed;}
std::string PlatformDiagnostics::Name(){
#if defined(_WIN32)
return"Windows";
#elif defined(__ANDROID__)
return"Android";
#elif defined(__APPLE__)
return"Apple";
#elif defined(__linux__)
return"Linux";
#else
return"Unknown";
#endif
}
std::uint64_t PlatformDiagnostics::ProcessId(){
#if defined(_WIN32)
return GetCurrentProcessId();
#else
return static_cast<std::uint64_t>(getpid());
#endif
}
std::size_t PlatformDiagnostics::HardwareConcurrency(){return std::max(1u,std::thread::hardware_concurrency());}
bool PlatformCrashHandler::SupportsNativeMinidump(){return false;}
}

#include <stdexcept>
#include <exception>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#endif
namespace GPlatform::Diagnostics {
void HealthMonitor::Register(HealthCheck c){if(c.name.empty()||!c.check)return;std::lock_guard l(mutex_);checks_.push_back(std::move(c));}
HealthSnapshot HealthMonitor::Evaluate()const{std::vector<HealthCheck>copy;{std::lock_guard l(mutex_);copy=checks_;}HealthSnapshot out;for(auto&c:copy){++out.checksRun;try{auto r=c.check();if(r)++out.checksPassed;else out.alerts.push_back({c.name,r.Message(),DiagnosticSeverity::Error});}catch(const std::exception&e){out.alerts.push_back({c.name,e.what(),DiagnosticSeverity::Error});}catch(...){out.alerts.push_back({c.name,"unknown exception",DiagnosticSeverity::Error});}}return out;}
std::string PlatformDiagnostics::Name(){
#if defined(_WIN32)
return "Windows";
#elif defined(__ANDROID__)
return "Android";
#elif defined(__APPLE__)
return "Apple";
#elif defined(__linux__)
return "Linux";
#else
return "Unknown";
#endif
}
std::uint64_t PlatformDiagnostics::ProcessId(){
#if defined(_WIN32)
return GetCurrentProcessId();
#else
return static_cast<std::uint64_t>(getpid());
#endif
}
std::size_t PlatformDiagnostics::HardwareConcurrency(){return std::max(1u,std::thread::hardware_concurrency());}
bool PlatformCrashHandler::SupportsNativeMinidump(){return false;}
}
