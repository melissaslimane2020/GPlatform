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
DiagnosticResult<void> DiagnosticStorage::Ensure(){std::error_code ec;std::filesystem::create_directories(root_,ec);return ec?DiagnosticResult<void>{DiagnosticError::IoFailure,ec.message()}:DiagnosticResult<void>{};}
std::vector<std::filesystem::path> LogArchiveManager::FindArchives(const std::filesystem::path& directory,std::string_view prefix){
 std::vector<std::filesystem::path> result;std::error_code ec;if(!std::filesystem::exists(directory,ec))return result;
 for(const auto& entry:std::filesystem::directory_iterator(directory,ec)){if(ec)break;if(entry.is_regular_file()&&entry.path().filename().string().rfind(prefix,0)==0)result.push_back(entry.path());}
 std::sort(result.begin(),result.end());return result;
}
DiagnosticResult<std::size_t> LogRetentionManager::Apply(const std::filesystem::path& directory,std::string_view prefix,const LogRetentionPolicy& policy){
 auto files=LogArchiveManager::FindArchives(directory,prefix);
 std::sort(files.begin(),files.end(),[](const auto&a,const auto&b){std::error_code ea,eb;return std::filesystem::last_write_time(a,ea)>std::filesystem::last_write_time(b,eb);});
 std::uintmax_t retainedBytes=0;std::size_t removed=0;const auto now=std::filesystem::file_time_type::clock::now();
 for(const auto& file:files){std::error_code ec;const auto size=std::filesystem::file_size(file,ec);if(ec)continue;const bool expired=(now-std::filesystem::last_write_time(file,ec))>policy.maxAge;if(expired||retainedBytes+size>policy.maxTotalBytes){std::filesystem::remove(file,ec);if(!ec)++removed;}else retainedBytes+=size;}
 return removed;
}
void HealthMonitor::Register(HealthCheck check){if(check.name.empty()||!check.check)return;std::lock_guard lock(mutex_);checks_.push_back(std::move(check));}
HealthSnapshot HealthMonitor::Evaluate()const{
 std::vector<HealthCheck> checks;{std::lock_guard lock(mutex_);checks=checks_;}
 HealthSnapshot result;for(const auto& check:checks){++result.checksRun;try{auto status=check.check();if(status)++result.checksPassed;else result.alerts.push_back({check.name,status.Message(),DiagnosticSeverity::Error});}catch(const std::exception& error){result.alerts.push_back({check.name,error.what(),DiagnosticSeverity::Error});}catch(...){result.alerts.push_back({check.name,"unknown health check exception",DiagnosticSeverity::Error});}}
 return result;
}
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
