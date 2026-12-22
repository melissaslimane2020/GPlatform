#include "Engine/Diagnostics/Metrics.hpp"
namespace Engine {
std::shared_ptr<std::atomic<std::int64_t>> Metrics::get(std::string_view n){std::lock_guard l(mutex_);auto& p=values_[std::string(n)];if(!p)p=std::make_shared<std::atomic<std::int64_t>>(0);return p;}
void Metrics::increment(std::string_view n,std::int64_t a){get(n)->fetch_add(a,std::memory_order_relaxed);}
void Metrics::set(std::string_view n,std::int64_t v){get(n)->store(v,std::memory_order_relaxed);}
std::int64_t Metrics::value(std::string_view n)const{std::lock_guard l(mutex_);auto i=values_.find(n);return i==values_.end()?0:i->second->load(std::memory_order_relaxed);}
std::map<std::string,std::int64_t,std::less<>> Metrics::snapshot()const{std::map<std::string,std::int64_t,std::less<>> r;std::lock_guard l(mutex_);for(auto& [k,v]:values_)r.emplace(k,v->load(std::memory_order_relaxed));return r;}
}
