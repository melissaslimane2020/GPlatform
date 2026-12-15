
#include <sstream>
#include <iomanip>
#include "GPlatform/Diagnostics/Core/DiagnosticsApi.hpp"
namespace GPlatform::Diagnostics {
TraceId TraceId::Generate(){static std::atomic<std::uint64_t>n{1};const auto a=static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());const auto b=n.fetch_add(1,std::memory_order_relaxed);std::ostringstream o;o<<std::hex<<std::setfill(static_cast<char>(48))<<std::setw(16)<<a<<std::setw(16)<<b;return{o.str()};}
std::shared_ptr<Span>Tracer::StartSpan(std::string name,const TraceContext*p){auto s=std::make_shared<Span>();s->context.traceId=p&&!p->traceId.Empty()?p->traceId:TraceId::Generate();s->context.parentSpanId=p?p->spanId:"";s->context.spanId=TraceId::Generate().value.substr(16,16);s->name=std::move(name);s->start=std::chrono::steady_clock::now();return s;}
void Tracer::EndSpan(const std::shared_ptr<Span>&s){if(!s||s->ended)return;s->end=std::chrono::steady_clock::now();s->ended=true;std::lock_guard l(mutex_);if(spans_.size()>=capacity_)spans_.erase(spans_.begin());spans_.push_back(*s);}
std::vector<Span>Tracer::Snapshot()const{std::lock_guard l(mutex_);return spans_;}void Tracer::Clear(){std::lock_guard l(mutex_);spans_.clear();}
}
