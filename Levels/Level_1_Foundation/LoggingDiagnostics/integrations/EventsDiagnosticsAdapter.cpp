#include "GPlatform/Diagnostics/Diagnostics.hpp"
#include <chrono>
#if __has_include("GPlatform/Events/EventMiddleware.hpp")
#include "GPlatform/Diagnostics/Adapters/EventBusDiagnosticsAdapter.hpp"
#define GPLATFORM_RUNTIME_DIAGNOSTICS_HAS_EVENTBUS 1
#endif
namespace GPlatform::Diagnostics::Integrations {
namespace {void Increment(const char*name,std::uint64_t value=1){if(value)DiagnosticsService::Instance().Metrics().GetCounter(name)->Increment(value);}}
void RecordEventDispatch(std::uint64_t count){Increment("events.dispatched",count);}
#ifdef GPLATFORM_RUNTIME_DIAGNOSTICS_HAS_EVENTBUS
GPlatform::Events::EventMiddleware MakeEventBusDiagnosticsMiddleware(){return [](const GPlatform::Events::EventContext&,const GPlatform::Events::EventNext&next){
 const auto start=std::chrono::steady_clock::now();Increment("events.published");GPlatform::Events::EventResult result;
 try{result=next();}catch(...){Increment("events.failed");throw;}
 Increment("events.delivered",result.delivered);
 if(result.status!=GPlatform::Events::EventStatus::Delivered&&result.status!=GPlatform::Events::EventStatus::NoSubscribers&&result.status!=GPlatform::Events::EventStatus::Accepted&&result.status!=GPlatform::Events::EventStatus::AcceptedQueued&&result.status!=GPlatform::Events::EventStatus::Stored)Increment("events.failed");
 auto elapsed=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count();Increment("events.dispatch_latency_us",static_cast<std::uint64_t>(elapsed));return result;
};}
#endif
}
