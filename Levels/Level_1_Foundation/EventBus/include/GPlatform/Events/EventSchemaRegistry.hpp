#pragma once
#include "EventSchema.hpp"
#include <algorithm>
#include <functional>
#include <mutex>
#include <optional>
#include <string_view>
#include <typeindex>
#include <unordered_map>
#include <vector>
namespace GPlatform::Events {
class EventSchemaRegistry final {
 struct Entry{EventSchemaDescriptor descriptor;std::function<bool(const void*,std::string&)>validate;};
public:
 template<EventType T>bool Register(){
  EventSchemaDescriptor d;
  if constexpr(requires{EventSchema<T>::Descriptor();})d=EventSchema<T>::Descriptor();
  else d={typeid(T).name(),"unassigned",EventSchema<T>::Version};
  return Register<T>(std::move(d));
 }
 template<EventType T>bool Register(EventSchemaDescriptor d){
  if(!d.Valid())return false;
  std::scoped_lock lock(mutex_);const auto key=std::type_index(typeid(T));
  if(entries_.contains(key))return false;
  for(const auto&[type,e]:entries_){(void)type;if(e.descriptor.name==d.name)return false;}
  entries_.emplace(key,Entry{std::move(d),[](const void*p,std::string&e){return EventSchema<T>::Validate(*static_cast<const T*>(p),e);}});
  return true;
 }
 template<EventType T>bool Validate(const T&v,std::string&e)const{
  std::function<bool(const void*,std::string&)>fn;
  {std::scoped_lock lock(mutex_);auto i=entries_.find(std::type_index(typeid(T)));if(i!=entries_.end())fn=i->second.validate;}
  return fn?fn(&v,e):EventSchema<T>::Validate(v,e);
 }
 template<EventType T>bool Validate(const T&v,std::uint32_t version,std::string&e)const{
  {std::scoped_lock lock(mutex_);auto i=entries_.find(std::type_index(typeid(T)));if(i!=entries_.end()&&i->second.descriptor.version!=version){e="Event schema version mismatch";return false;}}
  return Validate(v,e);
 }
 template<EventType T>std::optional<EventSchemaDescriptor> Find()const{
  std::scoped_lock lock(mutex_);auto i=entries_.find(std::type_index(typeid(T)));if(i==entries_.end())return std::nullopt;return i->second.descriptor;
 }
 std::optional<EventSchemaDescriptor> Find(std::string_view name)const{
  std::scoped_lock lock(mutex_);for(const auto&[type,e]:entries_){(void)type;if(e.descriptor.name==name)return e.descriptor;}return std::nullopt;
 }
 std::vector<EventSchemaDescriptor> Snapshot()const{
  std::scoped_lock lock(mutex_);std::vector<EventSchemaDescriptor> out;out.reserve(entries_.size());
  for(const auto&[type,e]:entries_){(void)type;out.push_back(e.descriptor);}
  std::sort(out.begin(),out.end(),[](const auto&a,const auto&b){return a.name<b.name;});return out;
 }
private:mutable std::mutex mutex_;std::unordered_map<std::type_index,Entry>entries_;
};
} // namespace GPlatform::Events
