#include "Engine/Runtime/RuntimeObservability.hpp"
#include <algorithm>
#include <chrono>
#include <limits>
namespace Engine {
std::string RuntimeObservability::bounded(std::string_view s,std::size_t n){return std::string(s.substr(0,n));}
RuntimeObservability::RuntimeObservability(std::size_t n):event_capacity_(std::clamp<std::size_t>(n,1,4096)){}
void RuntimeObservability::add_duration(std::uint64_t& total,std::uint64_t& maximum,std::uint64_t n){total=n>std::numeric_limits<std::uint64_t>::max()-total?std::numeric_limits<std::uint64_t>::max():total+n;maximum=std::max(maximum,n);}
void RuntimeObservability::append_event_locked(std::string_view c,std::string_view s,std::string_view m){
 if(events_.size()==event_capacity_){events_.pop_front();if(dropped_events_!=UINT64_MAX)++dropped_events_;}
 auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
 events_.push_back({next_sequence_++,static_cast<std::uint64_t>(std::max<std::int64_t>(0,ns)),bounded(c,48),bounded(s,128),bounded(m,256)});
 if(next_sequence_==0)next_sequence_=1;
}
void RuntimeObservability::set_engine_state(std::string_view s){std::lock_guard l(mutex_);engine_state_=bounded(s,32);append_event_locked("lifecycle",{},engine_state_);}
void RuntimeObservability::set_tick_count(std::uint64_t n){std::lock_guard l(mutex_);tick_count_=n;}
void RuntimeObservability::record_event(std::string_view c,std::string_view s,std::string_view m){std::lock_guard l(mutex_);append_event_locked(c,s,m);}
void RuntimeObservability::record_initialize(std::string_view n,std::uint64_t ns,bool ok){std::lock_guard l(mutex_);auto& x=subsystems_[bounded(n,128)];x.subsystem=bounded(n,128);++x.initialize_calls;if(!ok)++x.initialize_failures;add_duration(x.initialize_total_ns,x.initialize_max_ns,ns);}
void RuntimeObservability::record_update(std::string_view n,std::uint64_t ns,bool ok){std::lock_guard l(mutex_);auto& x=subsystems_[bounded(n,128)];x.subsystem=bounded(n,128);++x.update_calls;if(!ok)++x.update_failures;add_duration(x.update_total_ns,x.update_max_ns,ns);}
void RuntimeObservability::record_shutdown(std::string_view n,std::uint64_t ns){std::lock_guard l(mutex_);auto& x=subsystems_[bounded(n,128)];x.subsystem=bounded(n,128);++x.shutdown_calls;add_duration(x.shutdown_total_ns,x.shutdown_max_ns,ns);}
void RuntimeObservability::record_tick(std::uint64_t ns,std::uint64_t tick){std::lock_guard l(mutex_);tick_count_=tick;++ticks_observed_;last_tick_ns_=ns;add_duration(total_tick_ns_,max_tick_ns_,ns);}
RuntimeObservabilitySnapshot RuntimeObservability::snapshot()const{std::lock_guard l(mutex_);RuntimeObservabilitySnapshot s;s.engine_state=engine_state_;s.tick_count=tick_count_;s.ticks_observed=ticks_observed_;s.total_tick_ns=total_tick_ns_;s.last_tick_ns=last_tick_ns_;s.max_tick_ns=max_tick_ns_;s.dropped_events=dropped_events_;for(const auto& [k,v]:subsystems_)s.subsystems.push_back(v);s.events.assign(events_.begin(),events_.end());return s;}
void RuntimeObservability::reset(){std::lock_guard l(mutex_);subsystems_.clear();events_.clear();next_sequence_=1;dropped_events_=0;engine_state_="created";tick_count_=ticks_observed_=total_tick_ns_=last_tick_ns_=max_tick_ns_=0;}
}
