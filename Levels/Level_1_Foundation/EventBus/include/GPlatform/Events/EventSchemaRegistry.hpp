#pragma once
#include "EventSchema.hpp"
#include <functional>
#include <mutex>
#include <typeindex>
#include <unordered_map>
namespace GPlatform::Events {
class EventSchemaRegistry final {
 struct Entry{std::function<bool(const void*,std::string&)>validate;};
public:
 template<EventType T>bool Register(){std::scoped_lock l(mutex_);auto k=std::type_index(typeid(T));if(entries_.contains(k))return false;entries_.emplace(k,Entry{[](const void*p,std::string&e){return EventSchema<T>::Validate(*static_cast<const T*>(p),e);}});return true;}
 template<EventType T>bool Validate(const T&v,std::string&e)const{std::function<bool(const void*,std::string&)>fn;{std::scoped_lock l(mutex_);auto i=entries_.find(std::type_index(typeid(T)));if(i!=entries_.end())fn=i->second.validate;}return fn?fn(&v,e):EventSchema<T>::Validate(v,e);}
private:mutable std::mutex mutex_;std::unordered_map<std::type_index,Entry>entries_;
};
}
