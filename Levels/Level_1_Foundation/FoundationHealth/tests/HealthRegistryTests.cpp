#include "GPlatform/FoundationHealth/HealthRegistry.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <stdexcept>
#include <thread>
using namespace GPlatform::FoundationHealth;
using namespace std::chrono_literals;
int main(){
 HealthRegistry registry;assert(registry.Evaluate().state==HealthState::Unknown);
 assert(registry.Register({"storage","Storage",true,[]{return HealthCheckResult{HealthState::Healthy,"ready"};}}));
 assert(!registry.Register({"storage","Storage",true,[]{return HealthCheckResult{};}}));
 assert(registry.Register({"network","Network",false,[]{return HealthCheckResult{HealthState::Degraded,"offline; local mode"};}}));
 auto report=registry.Evaluate();assert(report.state==HealthState::Degraded&&report.healthy==1&&report.degraded==1&&report.checks.size()==2&&report.registryRevision==2);
 assert(registry.Register({"critical-unknown","CriticalService",true,[]{return HealthCheckResult{HealthState::Unknown,"not probed"};}}));
 assert(registry.Evaluate().state==HealthState::Unhealthy);assert(registry.Unregister("critical-unknown"));
 assert(registry.Register({"throws","Plugin",false,[]()->HealthCheckResult{throw std::runtime_error("probe failed");}}));
 report=registry.Evaluate();assert(report.state==HealthState::Unhealthy&&report.unhealthy==1);
 assert(registry.Register({"self-remove","Lifecycle",false,[&registry]{registry.Unregister("self-remove");return HealthCheckResult{HealthState::Healthy,{}};}}));
 report=registry.Evaluate();assert(report.checks.size()==4);assert(!registry.Unregister("self-remove"));
 assert(registry.Unregister("throws"));assert(registry.Unregister("network"));assert(registry.Unregister("storage"));assert(registry.Evaluate().state==HealthState::Unknown);
 HealthRegistry deadlines;std::atomic_bool timeoutObserved{false};
 HealthCheck slow;slow.id="cooperative-timeout";slow.component="SlowService";slow.critical=true;slow.timeout=25ms;
 slow.runCancellable=[&timeoutObserved](std::stop_token token){while(!token.stop_requested())std::this_thread::sleep_for(1ms);timeoutObserved.store(true,std::memory_order_release);return HealthCheckResult{HealthState::Healthy,"stopped"};};
 assert(deadlines.Register(std::move(slow)));auto start=std::chrono::steady_clock::now();report=deadlines.Evaluate();
 assert(report.checks.size()==1&&report.checks.front().timedOut&&report.checks.front().state==HealthState::Unhealthy&&report.state==HealthState::Unhealthy);
 assert(std::chrono::steady_clock::now()-start<500ms);
 for(int i=0;i<100&&!timeoutObserved.load(std::memory_order_acquire);++i)std::this_thread::sleep_for(1ms);assert(timeoutObserved.load(std::memory_order_acquire));
 HealthRegistry cancellation;std::atomic_bool cancellationObserved{false};
 HealthCheck cancellable;cancellable.id="caller-cancel";cancellable.component="CancellableService";cancellable.timeout=2s;
 cancellable.runCancellable=[&cancellationObserved](std::stop_token token){while(!token.stop_requested())std::this_thread::sleep_for(1ms);cancellationObserved.store(true,std::memory_order_release);return HealthCheckResult{HealthState::Healthy,"cancelled"};};
 assert(cancellation.Register(std::move(cancellable)));std::stop_source callerStop;
 std::jthread cancelAfterDelay([&callerStop]{std::this_thread::sleep_for(20ms);callerStop.request_stop();});
 start=std::chrono::steady_clock::now();report=cancellation.Evaluate(callerStop.get_token());
 assert(std::chrono::steady_clock::now()-start<500ms);assert(report.cancelled&&report.checks.size()==1&&report.checks.front().cancelled&&report.checks.front().state==HealthState::Unknown);
 cancelAfterDelay.join();for(int i=0;i<100&&!cancellationObserved.load(std::memory_order_acquire);++i)std::this_thread::sleep_for(1ms);assert(cancellationObserved.load(std::memory_order_acquire));
 HealthCheck invalid;invalid.id="invalid-timeout";invalid.component="Invalid";invalid.timeout=0ms;invalid.run=[]{return HealthCheckResult{};};assert(!deadlines.Register(std::move(invalid)));
}
