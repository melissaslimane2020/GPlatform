#pragma once
#include "EventSchema.hpp"
#include <algorithm>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string_view>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>
namespace GPlatform::Events {
class EventSchemaRegistry final {
 struct Entry{EventSchemaDescriptor descriptor;std::function<bool(const void*,std::string&)>validate;};
public:
 template<EventType T>bool Register(){EventSchemaDescriptor descriptor;if constexpr(requires{EventSchema<T>::Descriptor();})descriptor=EventSchema<T>::Descriptor();else descriptor={typeid(T).name(),"unassigned",EventSchema<T>::Version,SchemaCompatibility::Strict,DataClassification::Internal,1024*1024,false,0};return Register<T>(std::move(descriptor));}
 template<EventType T>bool Register(EventSchemaDescriptor d){if(!d.Valid())return false;std::scoped_lock lock(mutex_);auto& versions=entries_[std::type_index(typeid(T))];if(versions.contains(d.version))return false;
  if(!versions.empty()){const auto& p=versions.rbegin()->second.descriptor;if(p.name!=d.name||p.owner!=d.owner||d.version<=p.version)return false;}
  for(const auto&[type,items]:entries_){if(type==std::type_index(typeid(T)))continue;for(const auto&[v,e]:items){(void)v;if(e.descriptor.name==d.name)return false;}}
  Entry e{std::move(d),[](const void*p,std::string&error){return EventSchema<T>::Validate(*static_cast<const T*>(p),error);}};versions.emplace(e.descriptor.version,std::move(e));return true;}
 template<EventType T>bool Validate(const T&v,std::string&e)const{return Validate(v,EventSchema<T>::Version,e);}
 template<EventType T>bool Validate(const T&v,std::uint32_t version,std::string&e)const{std::function<bool(const void*,std::string&)> fn;{std::scoped_lock lock(mutex_);auto i=entries_.find(std::type_index(typeid(T)));if(i!=entries_.end()){auto x=i->second.find(version);if(x==i->second.end()){e="Event schema version mismatch";return false;}fn=x->second.validate;}else if(version!=EventSchema<T>::Version){e="Event schema version mismatch";return false;}}return fn?fn(&v,e):EventSchema<T>::Validate(v,e);}
 template<EventType T>std::optional<EventSchemaDescriptor> Find()const{std::scoped_lock lock(mutex_);auto i=entries_.find(std::type_index(typeid(T)));if(i==entries_.end()||i->second.empty())return{};return i->second.rbegin()->second.descriptor;}
 template<EventType T>std::optional<EventSchemaDescriptor> Find(std::uint32_t v)const{std::scoped_lock lock(mutex_);auto i=entries_.find(std::type_index(typeid(T)));if(i==entries_.end())return{};auto x=i->second.find(v);return x==i->second.end()?std::optional<EventSchemaDescriptor>{}:x->second.descriptor;}
 template<EventType T>std::optional<EventSchemaDescriptor> Descriptor(std::uint32_t v=EventSchema<T>::Version)const{return Find<T>(v);}
 std::optional<EventSchemaDescriptor> Find(std::string_view name)const{std::scoped_lock lock(mutex_);for(const auto&[t,versions]:entries_){(void)t;if(!versions.empty()&&versions.rbegin()->second.descriptor.name==name)return versions.rbegin()->second.descriptor;}return{};}
 std::vector<EventSchemaDescriptor> Snapshot()const{std::scoped_lock lock(mutex_);std::vector<EventSchemaDescriptor> out;for(const auto&[t,v]:entries_){(void)t;if(!v.empty())out.push_back(v.rbegin()->second.descriptor);}std::sort(out.begin(),out.end(),[](const auto&a,const auto&b){return a.name<b.name;});return out;}
 template<EventType T>bool Compatible(std::uint32_t producer,std::uint32_t consumer)const{if(producer==consumer)return true;std::scoped_lock lock(mutex_);auto i=entries_.find(std::type_index(typeid(T)));if(i==entries_.end())return false;auto v=i->second.find(std::max(producer,consumer));if(v==i->second.end())return false;auto p=v->second.descriptor.compatibility;return p==SchemaCompatibility::Full||(producer>consumer&&p==SchemaCompatibility::Backward)||(producer<consumer&&p==SchemaCompatibility::Forward);}
private:mutable std::mutex mutex_;std::unordered_map<std::type_index,std::map<std::uint32_t,Entry>> entries_;
};
}