#include "GPlatform/Diagnostics/Core/DiagnosticsApi.hpp"
namespace GPlatform::Diagnostics {
void Profiler::Record(std::string n,double ms){std::lock_guard l(mutex_);auto&e=data_.entries[n];if(e.calls++==0)e.minMs=e.maxMs=ms;else{e.minMs=std::min(e.minMs,ms);e.maxMs=std::max(e.maxMs,ms);}e.totalMs+=ms;}
ProfileSnapshot Profiler::Snapshot()const{std::lock_guard l(mutex_);return data_;}void Profiler::Reset(){std::lock_guard l(mutex_);data_={};}
}
