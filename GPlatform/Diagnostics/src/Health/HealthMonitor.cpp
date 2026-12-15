#include <exception>
#include "GPlatform/Diagnostics/Core/DiagnosticsApi.hpp"
#include <sstream>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#endif
namespace GPlatform::Diagnostics {
void HealthMonitor::Register(HealthCheck check){if(check.name.empty()||!check.check)return;std::lock_guard lock(mutex_);checks_.push_back(std::move(check));}
HealthSnapshot HealthMonitor::Evaluate(const AlertPolicy& policy)const{
 std::vector<HealthCheck> checks;{std::lock_guard lock(mutex_);checks=checks_;}
 HealthSnapshot result;for(const auto& check:checks){++result.checksRun;try{auto status=check.check();if(status)++result.checksPassed;else result.alerts.push_back({check.name,status.Message(),policy.failureSeverity});}catch(const std::exception& error){result.alerts.push_back({check.name,policy.includeExceptionText?error.what():"health check threw an exception",policy.failureSeverity});}catch(...){result.alerts.push_back({check.name,"unknown health check exception",policy.failureSeverity});}}
 return result;
}
}
