#pragma once
#include "ConfigurationEvents.hpp"
#include <functional>
#include <map>
#include <mutex>
namespace GPlatform::Configuration {
class ConfigurationWatcher { mutable std::mutex mutex_; std::map<std::uint64_t,std::function<void(const ConfigurationChangedEvent&)>> callbacks_; std::uint64_t next_{1};
public:
 std::uint64_t Subscribe(std::function<void(const ConfigurationChangedEvent&)> f){std::lock_guard l(mutex_);auto id=next_++;callbacks_.emplace(id,std::move(f));return id;}
 bool Unsubscribe(std::uint64_t id){std::lock_guard l(mutex_);return callbacks_.erase(id)!=0;}
 void Notify(const ConfigurationChangedEvent& e)const {std::map<std::uint64_t,std::function<void(const ConfigurationChangedEvent&)>> copy;{std::lock_guard l(mutex_);copy=callbacks_;}for(const auto& [id,fn]:copy){(void)id;try{fn(e);}catch(...){}}}
};
}

