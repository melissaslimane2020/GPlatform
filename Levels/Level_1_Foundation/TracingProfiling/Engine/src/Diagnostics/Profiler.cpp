#include "Engine/Diagnostics/Profiler.hpp"
#include <algorithm>
namespace Engine {
void Profiler::record(std::string_view n,std::uint64_t ns){std::lock_guard l(mutex_);auto& s=samples_[std::string(n)];++s.calls;s.total_ns+=ns;s.min_ns=s.calls==1?ns:std::min(s.min_ns,ns);s.max_ns=std::max(s.max_ns,ns);}
std::map<std::string,ProfileSample,std::less<>> Profiler::snapshot()const{std::lock_guard l(mutex_);return samples_;}
void Profiler::reset(){std::lock_guard l(mutex_);samples_.clear();}
ProfileScope::ProfileScope(Profiler& p,std::string n):profiler_(&p),name_(std::move(n)),start_(std::chrono::steady_clock::now()){}
ProfileScope::~ProfileScope(){auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start_).count();profiler_->record(name_,static_cast<std::uint64_t>(ns));}
}
