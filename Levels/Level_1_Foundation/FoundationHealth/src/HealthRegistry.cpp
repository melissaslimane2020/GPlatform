#include "GPlatform/FoundationHealth/HealthRegistry.hpp"
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <condition_variable>
#include <exception>
#include <memory>
#include <thread>
#include <utility>
namespace GPlatform::FoundationHealth {
namespace {
constexpr std::size_t MaxConcurrentProbeWorkers=32;
std::atomic_size_t activeProbeWorkers{0};
HealthState Combine(HealthState current,HealthState next,bool critical) {
 if(next==HealthState::Unknown)return critical?HealthState::Unhealthy:(current==HealthState::Unhealthy?current:HealthState::Unknown);
 if(next==HealthState::Unhealthy)return HealthState::Unhealthy;
 if(next==HealthState::Degraded&&current!=HealthState::Unhealthy)return HealthState::Degraded;
 if(current==HealthState::Unknown)return HealthState::Unknown;
 return current;
}
struct Completion { std::mutex mutex; std::condition_variable condition; bool done{false}; HealthCheckResult result; };
HealthCheckReport Execute(const HealthCheck& check,std::stop_token evaluationToken) {
 const auto started=std::chrono::steady_clock::now();
 const auto elapsed=[&]{return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-started);};
 const auto failure=check.critical?HealthState::Unhealthy:HealthState::Degraded;
 if(evaluationToken.stop_requested())return {check.id,check.component,HealthState::Unknown,check.critical,elapsed(),"evaluation cancelled before probe execution",false,true};
 if(check.timeout<=std::chrono::milliseconds::zero())return {check.id,check.component,failure,check.critical,elapsed(),"probe timeout must be greater than zero",true,false};
 auto active=activeProbeWorkers.load(std::memory_order_relaxed);
 do { if(active>=MaxConcurrentProbeWorkers)return {check.id,check.component,failure,check.critical,elapsed(),"probe worker capacity exhausted",false,false}; }
 while(!activeProbeWorkers.compare_exchange_weak(active,active+1,std::memory_order_acq_rel,std::memory_order_relaxed));
 auto completion=std::make_shared<Completion>(); std::stop_source stop;
 std::stop_callback cancel(evaluationToken,[&stop,&completion]{stop.request_stop();completion->condition.notify_all();});
 std::thread worker;
 try {
  worker=std::thread([completion,check,token=stop.get_token()]() mutable {
   struct Count { ~Count(){activeProbeWorkers.fetch_sub(1,std::memory_order_acq_rel);} } count;
   HealthCheckResult result;
   try { result=check.runCancellable?check.runCancellable(token):check.run(); }
   catch(const std::exception& e){result={HealthState::Unhealthy,e.what()};}
   catch(...){result={HealthState::Unhealthy,"health check threw a non-standard exception"};}
   {std::lock_guard lock(completion->mutex);completion->result=std::move(result);completion->done=true;}
   completion->condition.notify_all();
  });
 } catch(const std::exception& e) {
  activeProbeWorkers.fetch_sub(1,std::memory_order_acq_rel);
  return {check.id,check.component,HealthState::Unhealthy,check.critical,elapsed(),std::string("failed to start probe worker: ")+e.what(),false,false};
 } catch(...) {
  activeProbeWorkers.fetch_sub(1,std::memory_order_acq_rel);
  return {check.id,check.component,HealthState::Unhealthy,check.critical,elapsed(),"failed to start probe worker",false,false};
 }
 bool done=false;
 {std::unique_lock lock(completion->mutex);completion->condition.wait_until(lock,started+check.timeout,[&]{return completion->done||evaluationToken.stop_requested();});done=completion->done;}
 if(done) {
  worker.join();std::lock_guard lock(completion->mutex);
  return {check.id,check.component,completion->result.state,check.critical,elapsed(),std::move(completion->result.message),false,false};
 }
 const bool cancelled=evaluationToken.stop_requested();stop.request_stop();worker.detach();
 return {check.id,check.component,cancelled?HealthState::Unknown:failure,check.critical,elapsed(),
  cancelled?"probe cancelled; cooperative stop requested":"probe deadline exceeded; cooperative stop requested",!cancelled,cancelled};
}
}
HealthCheck MakeFilesystemHealthCheck(
    std::string id, std::string component, std::filesystem::path directory,
    std::uintmax_t minimumAvailableBytes, std::chrono::milliseconds timeout, bool critical) {
    HealthCheck check;
    check.id = std::move(id);
    check.component = std::move(component);
    check.critical = critical;
    check.timeout = timeout;
    check.runCancellable = [directory = std::move(directory), minimumAvailableBytes](std::stop_token stop) {
        if (stop.stop_requested()) return HealthCheckResult{HealthState::Unknown, "filesystem probe cancelled"};
        std::error_code error;
        const bool exists = std::filesystem::exists(directory, error);
        if (error) return HealthCheckResult{HealthState::Unhealthy, "filesystem existence check failed: " + error.message()};
        if (!exists) return HealthCheckResult{HealthState::Unhealthy, "monitored filesystem path does not exist"};
        const bool isDirectory = std::filesystem::is_directory(directory, error);
        if (error) return HealthCheckResult{HealthState::Unhealthy, "filesystem type check failed: " + error.message()};
        if (!isDirectory) return HealthCheckResult{HealthState::Unhealthy, "monitored filesystem path is not a directory"};
        if (stop.stop_requested()) return HealthCheckResult{HealthState::Unknown, "filesystem probe cancelled"};
        const auto space = std::filesystem::space(directory, error);
        if (error) return HealthCheckResult{HealthState::Unhealthy, "filesystem capacity query failed: " + error.message()};
        if (space.available < minimumAvailableBytes)
            return HealthCheckResult{HealthState::Degraded, "available filesystem bytes below configured threshold: " + std::to_string(space.available)};
        return HealthCheckResult{HealthState::Healthy, "filesystem available bytes: " + std::to_string(space.available)};
    };
    return check;
}

bool HealthRegistry::Register(HealthCheck check) {
 if(check.id.empty()||check.component.empty()||(!check.run&&!check.runCancellable)||(check.run&&check.runCancellable)||check.timeout<=std::chrono::milliseconds::zero())return false;
 std::lock_guard lock(mutex_);
 if(std::any_of(checks_.begin(),checks_.end(),[&](const auto& item){return item.id==check.id;}))return false;
 checks_.push_back(std::move(check));++revision_;return true;
}
bool HealthRegistry::Unregister(const std::string& id) {
 std::lock_guard lock(mutex_);const auto old=checks_.size();std::erase_if(checks_,[&](const auto& item){return item.id==id;});
 if(checks_.size()==old)return false;++revision_;return true;
}
HealthReport HealthRegistry::Evaluate(std::stop_token cancellation) const {
 std::vector<HealthCheck> snapshot;HealthReport report;
 {std::lock_guard lock(mutex_);snapshot=checks_;report.registryRevision=revision_;}
 report.evaluatedAt=std::chrono::system_clock::now();report.state=snapshot.empty()?HealthState::Unknown:HealthState::Healthy;
 for(const auto& check:snapshot) {
  if(cancellation.stop_requested()){report.cancelled=true;report.state=HealthState::Unknown;break;}
  auto item=Execute(check,cancellation);
  switch(item.state){case HealthState::Healthy:++report.healthy;break;case HealthState::Degraded:++report.degraded;break;case HealthState::Unhealthy:++report.unhealthy;break;case HealthState::Unknown:++report.unknown;break;}
  report.state=Combine(report.state,item.state,check.critical);report.cancelled=report.cancelled||item.cancelled;
  report.checks.push_back(std::move(item));if(report.cancelled)break;
 }
 return report;
}
std::uint64_t HealthRegistry::Revision() const {std::lock_guard lock(mutex_);return revision_;}
} // namespace GPlatform::FoundationHealth
