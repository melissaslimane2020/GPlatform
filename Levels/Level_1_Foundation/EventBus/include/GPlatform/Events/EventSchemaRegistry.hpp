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
 static const EventSchemaField* Field(const EventSchemaDescriptor&d,const std::string&name){
  auto i=std::find_if(d.fields.begin(),d.fields.end(),[&](const auto&f){return f.name==name;});
  return i==d.fields.end()?nullptr:&*i;
 }
 static bool EnumSubset(const EventSchemaField&producer,const EventSchemaField&consumer){
  if(consumer.enumValues.empty())return true;
  if(producer.enumValues.empty())return false;
  return std::all_of(producer.enumValues.begin(),producer.enumValues.end(),[&](const auto&v){return std::find(consumer.enumValues.begin(),consumer.enumValues.end(),v)!=consumer.enumValues.end();});
 }
 // New consumer reading old producer payloads (backward compatibility).
 static bool CanReadOlder(const EventSchemaDescriptor&newConsumer,const EventSchemaDescriptor&oldProducer){
  if(newConsumer.fields.empty()||oldProducer.fields.empty())return false;
  for(const auto&required:newConsumer.fields){
   if(!required.required||required.hasDefault)continue;
   const auto*old=Field(oldProducer,required.name);
   if(!old||old->type!=required.type||!EnumSubset(*old,required))return false;
  }
  return true;
 }
 // Old consumer reading new producer payloads (forward compatibility).
 static bool CanReadNewer(const EventSchemaDescriptor&oldConsumer,const EventSchemaDescriptor&newProducer){
  if(oldConsumer.fields.empty()||newProducer.fields.empty())return false;
  for(const auto&expected:oldConsumer.fields){
   const auto*newField=Field(newProducer,expected.name);
   if(!newField){if(expected.required)return false;continue;}
   if(newField->type!=expected.type||!EnumSubset(*newField,expected))return false;
   if(expected.required&&!newField->required&&!newField->hasDefault)return false;
  }
  return true;
 }
public:
 template<EventType T>bool Register(){
  EventSchemaDescriptor descriptor;
  if constexpr(requires{EventSchema<T>::Descriptor();})descriptor=EventSchema<T>::Descriptor();
  else descriptor={"unassigned","unassigned",EventSchema<T>::Version,SchemaCompatibility::Strict,DataClassification::Internal,1024*1024,false,0};
  return Register<T>(std::move(descriptor));
 }
 template<EventType T>bool Register(EventSchemaDescriptor d){
  if(!d.Valid())return false;
  std::scoped_lock lock(mutex_);auto&versions=entries_[std::type_index(typeid(T))];
  if(versions.contains(d.version))return false;
  if(!versions.empty()){
   const auto&p=versions.rbegin()->second.descriptor;
   if(p.name!=d.name||p.owner!=d.owner||d.version<=p.version)return false;
   if(d.compatibility==SchemaCompatibility::Backward&&!CanReadOlder(d,p))return false;
   if(d.compatibility==SchemaCompatibility::Forward&&!CanReadNewer(p,d))return false;
   if(d.compatibility==SchemaCompatibility::Full&&(!CanReadOlder(d,p)||!CanReadNewer(p,d)))return false;
  }
  for(const auto&[type,items]:entries_){if(type==std::type_index(typeid(T)))continue;for(const auto&[v,e]:items){(void)v;if(e.descriptor.name==d.name)return false;}}
  Entry e{std::move(d),[](const void*p,std::string&error){return EventSchema<T>::Validate(*static_cast<const T*>(p),error);}};
  versions.emplace(e.descriptor.version,std::move(e));return true;
 }
 template<class T>bool Validate(const T&v,std::string&e)const{return Validate(v,EventSchema<T>::Version,e);}
 template<class T>bool Validate(const T&v,std::uint32_t version,std::string&e)const{
  std::function<bool(const void*,std::string&)>fn;
  {std::scoped_lock lock(mutex_);auto i=entries_.find(std::type_index(typeid(T)));
   if(i!=entries_.end()){auto x=i->second.find(version);if(x==i->second.end()){e="Event schema version mismatch";return false;}fn=x->second.validate;}
   else if(version!=EventSchema<T>::Version){e="Event schema version mismatch";return false;}}
  return fn?fn(&v,e):EventSchema<T>::Validate(v,e);
 }
 template<class T>std::optional<EventSchemaDescriptor>Find()const{
  std::scoped_lock lock(mutex_);auto i=entries_.find(std::type_index(typeid(T)));
  if(i==entries_.end()||i->second.empty())return{};return i->second.rbegin()->second.descriptor;
 }
 template<class T>std::optional<EventSchemaDescriptor>Find(std::uint32_t v)const{
  std::scoped_lock lock(mutex_);auto i=entries_.find(std::type_index(typeid(T)));if(i==entries_.end())return{};
  auto x=i->second.find(v);return x==i->second.end()?std::optional<EventSchemaDescriptor>{}:x->second.descriptor;
 }
 template<class T>std::optional<EventSchemaDescriptor>Descriptor(std::uint32_t v=EventSchema<T>::Version)const{return Find<T>(v);}
 std::optional<EventSchemaDescriptor>Find(std::string_view name)const{
  std::scoped_lock lock(mutex_);for(const auto&[type,versions]:entries_){(void)type;if(!versions.empty()&&versions.rbegin()->second.descriptor.name==name)return versions.rbegin()->second.descriptor;}return{};
 }
 std::vector<EventSchemaDescriptor>Snapshot()const{
  std::scoped_lock lock(mutex_);std::vector<EventSchemaDescriptor>out;
  for(const auto&[type,versions]:entries_){(void)type;if(!versions.empty())out.push_back(versions.rbegin()->second.descriptor);}
  std::sort(out.begin(),out.end(),[](const auto&a,const auto&b){return a.name<b.name;});return out;
 }
 std::vector<EventSchemaDescriptor>SnapshotAll()const{
  std::scoped_lock lock(mutex_);std::vector<EventSchemaDescriptor>out;
  for(const auto&[type,versions]:entries_){(void)type;for(const auto&[version,entry]:versions){(void)version;out.push_back(entry.descriptor);}}
  std::sort(out.begin(),out.end(),[](const auto&a,const auto&b){return a.name<b.name||(a.name==b.name&&a.version<b.version);});return out;
 }
 template<class T>bool Compatible(std::uint32_t producer,std::uint32_t consumer)const{
  if(producer==consumer)return true;std::scoped_lock lock(mutex_);
  auto i=entries_.find(std::type_index(typeid(T)));if(i==entries_.end())return false;
  auto p=i->second.find(producer),c=i->second.find(consumer);if(p==i->second.end()||c==i->second.end())return false;
  return producer>consumer?CanReadNewer(c->second.descriptor,p->second.descriptor):CanReadOlder(c->second.descriptor,p->second.descriptor);
 }
private:
 mutable std::mutex mutex_;
 std::unordered_map<std::type_index,std::map<std::uint32_t,Entry>>entries_;
};
} // namespace GPlatform::Events
