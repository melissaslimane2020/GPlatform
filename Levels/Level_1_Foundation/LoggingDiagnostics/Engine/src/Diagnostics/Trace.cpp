#include "Engine/Diagnostics/Trace.hpp"
#include <functional>
#include <sstream>
namespace Engine {
void TraceRecorder::add(std::string n,std::uint64_t b,std::uint64_t e,std::thread::id t){std::lock_guard l(mutex_);spans_.push_back({std::move(n),b,e,t});}
std::vector<TraceSpan> TraceRecorder::snapshot()const{std::lock_guard l(mutex_);return spans_;}
void TraceRecorder::clear(){std::lock_guard l(mutex_);spans_.clear();}
std::string TraceRecorder::to_chrome_trace_json()const{auto s=snapshot();std::ostringstream o;o<<"{\"traceEvents\":[";bool first=true;for(auto& x:s){if(!first)o<<',';first=false;auto tid=std::hash<std::thread::id>{}(x.thread);o<<"{\"name\":\"";for(char c:x.name){if(c=='\\'||c=='\"')o<<'\\';if(c>=32)o<<c;}o<<"\",\"ph\":\"X\",\"ts\":"<<x.begin_ns/1000.0<<",\"dur\":"<<(x.end_ns-x.begin_ns)/1000.0<<",\"pid\":1,\"tid\":"<<tid<<'}';}o<<"]}";return o.str();}
TraceScope::TraceScope(TraceRecorder& r,std::string n):recorder_(&r),name_(std::move(n)){begin_=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());}
TraceScope::~TraceScope(){auto end=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());recorder_->add(std::move(name_),begin_,end,std::this_thread::get_id());}
}
