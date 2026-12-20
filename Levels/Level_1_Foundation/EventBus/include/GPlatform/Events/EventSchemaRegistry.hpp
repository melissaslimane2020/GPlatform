#pragma once
#include "EventSchema.hpp"
#include "EventJournal.hpp"
#include <algorithm>
#include <cstdlib>
#include <cmath>
#include <exception>
#include <functional>
#include <filesystem>
#include <memory>
#include <span>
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
 static bool Numeric(const std::string&text,long double&value){
  if(text.empty())return false;char*end=nullptr;value=std::strtold(text.c_str(),&end);return end==text.c_str()+text.size()&&std::isfinite(value);
 }
 static bool EnumSubset(const EventSchemaField&producer,const EventSchemaField&consumer){
  if(static_cast<unsigned>(producer.classification)>static_cast<unsigned>(consumer.classification))return false;
  if(!consumer.enumValues.empty()){
   if(producer.enumValues.empty())return false;
   if(!std::all_of(producer.enumValues.begin(),producer.enumValues.end(),[&](const auto&v){return std::find(consumer.enumValues.begin(),consumer.enumValues.end(),v)!=consumer.enumValues.end();}))return false;
  }
  long double producerBound=0,consumerBound=0;
  if(!consumer.minimum.empty()&&(!Numeric(producer.minimum,producerBound)||!Numeric(consumer.minimum,consumerBound)||producerBound<consumerBound))return false;
  if(!consumer.maximum.empty()&&(!Numeric(producer.maximum,producerBound)||!Numeric(consumer.maximum,consumerBound)||producerBound>consumerBound))return false;
  return true;
 }
 // New consumer reading old producer payloads (backward compatibility).
 static bool CanReadOlder(const EventSchemaDescriptor&newConsumer,const EventSchemaDescriptor&oldProducer){
  if(static_cast<unsigned>(oldProducer.classification)>static_cast<unsigned>(newConsumer.classification))return false;
  if(newConsumer.fields.empty()||oldProducer.fields.empty())return false;
  for(const auto&required:newConsumer.fields){
   if(!required.required||required.hasDefault)continue;
   const auto*old=Field(oldProducer,required.name);
   if(!old||old->type!=required.type||(!old->required&&!old->hasDefault)||!EnumSubset(*old,required))return false;
  }
  return true;
 }
 // Old consumer reading new producer payloads (forward compatibility).
 static bool CanReadNewer(const EventSchemaDescriptor&oldConsumer,const EventSchemaDescriptor&newProducer){
  if(static_cast<unsigned>(newProducer.classification)>static_cast<unsigned>(oldConsumer.classification))return false;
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
 // Attach a dedicated durable, versioned schema catalog. Existing registered
 // descriptors are flushed into it; historical descriptors are loaded first.
 bool EnablePersistence(const std::filesystem::path&path,std::string&error){
  if(path.empty()){error="Schema catalog path is empty";return false;}
  std::scoped_lock lock(mutex_);if(schemaJournal_){error="Schema persistence is already enabled";return false;}
  try{schemaJournal_=std::make_unique<EventJournal>(path);}catch(const std::exception&e){error=e.what();return false;}
  bool valid=true;const bool replayed=schemaJournal_->Replay([&](const JournalRecord&r){
   if(r.type!="SchemaDescriptor"){error="Unexpected schema catalog journal record";valid=false;return false;}
   EventSchemaDescriptor d;if(!DecodeDescriptor(r.payload,d)||!d.Valid()){error="Invalid persisted event schema descriptor";valid=false;return false;}
   for(const auto&[key,existing]:archived_){(void)key;if(existing.name==d.name&&existing.owner!=d.owner){error="Persisted schema name has conflicting owners";valid=false;return false;}}
   auto key=std::make_pair(d.name,d.version);auto i=archived_.find(key);
   if(i!=archived_.end()&&EncodeDescriptor(i->second)!=EncodeDescriptor(d)){error="Conflicting persisted schema identity";valid=false;return false;}
   archived_[std::move(key)]=std::move(d);return true;
  },error);
  if(!replayed||!valid){schemaJournal_.reset();archived_.clear();return false;}
  for(const auto&[type,versions]:entries_){(void)type;for(const auto&[version,entry]:versions){
   (void)version;const auto&d=entry.descriptor;auto key=std::make_pair(d.name,d.version);
   auto old=archived_.find(key);if(old!=archived_.end()){if(EncodeDescriptor(old->second)!=EncodeDescriptor(d)){error="Runtime schema conflicts with persisted catalog";schemaJournal_.reset();return false;}continue;}
   auto bytes=EncodeDescriptor(d);if(schemaJournal_->AppendDetailed("SchemaDescriptor",bytes)!=JournalAppendStatus::Committed){error="Could not durably persist registered schema";schemaJournal_.reset();return false;}archived_.emplace(std::move(key),d);
  }}
  return true;
 }
 // Schema descriptors are immutable compatibility history. Compaction removes journal
 // duplication but deliberately retains every published version.
 bool CompactPersistence(const std::filesystem::path&backupPath,std::string&error){
  std::scoped_lock lock(mutex_);if(!schemaJournal_){error="Schema persistence is not enabled";return false;}
  if(!schemaJournal_->BackupTo(backupPath,error))return false;
  std::vector<JournalRecord>snapshot;snapshot.reserve(archived_.size());
  for(const auto&[key,descriptor]:archived_){(void)key;auto bytes=EncodeDescriptor(descriptor);if(bytes.empty()){error="Could not encode archived schema descriptor";return false;}snapshot.push_back({0,"SchemaDescriptor",std::move(bytes)});}
  return schemaJournal_->Rewrite(snapshot,error);
 }
 bool RestorePersistenceBackup(const std::filesystem::path&backupPath,std::string&error){
  std::scoped_lock lock(mutex_);if(!schemaJournal_){error="Schema persistence is not enabled";return false;}
  if(!schemaJournal_->RestoreFrom(backupPath,error))return false;
  std::map<std::pair<std::string,std::uint32_t>,EventSchemaDescriptor>restored;
  const bool ok=schemaJournal_->Replay([&](const JournalRecord&r){if(r.type!="SchemaDescriptor"){error="Unexpected schema catalog journal record";return false;}EventSchemaDescriptor descriptor;if(!DecodeDescriptor(r.payload,descriptor)||!descriptor.Valid()){error="Invalid schema descriptor in backup";return false;}auto key=std::make_pair(descriptor.name,descriptor.version);auto existing=restored.find(key);if(existing!=restored.end()&&EncodeDescriptor(existing->second)!=EncodeDescriptor(descriptor)){error="Conflicting schema identity in backup";return false;}restored[std::move(key)]=std::move(descriptor);return true;},error);
  if(!ok)return false;
  for(const auto&[type,versions]:entries_){(void)type;for(const auto&[version,entry]:versions){(void)version;const auto&descriptor=entry.descriptor;auto key=std::make_pair(descriptor.name,descriptor.version);auto existing=restored.find(key);if(existing!=restored.end()&&EncodeDescriptor(existing->second)!=EncodeDescriptor(descriptor)){error="Restored catalog conflicts with a registered runtime schema";return false;}restored[key]=descriptor;}}
  archived_=std::move(restored);return true;
 }
 JournalStorageMetrics StorageMetrics()const noexcept{std::scoped_lock lock(mutex_);return schemaJournal_?schemaJournal_->StorageMetrics():JournalStorageMetrics{};}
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
  const EventSchemaDescriptor*previous=nullptr;
  if(!versions.empty())previous=&versions.rbegin()->second.descriptor;
  for(const auto&[key,archived]:archived_)if(key.first==d.name&&key.second<d.version&&(!previous||archived.version>previous->version))previous=&archived;
  if(previous){
   if(previous->name!=d.name||previous->owner!=d.owner||d.version<=previous->version)return false;
   if(d.compatibility==SchemaCompatibility::Backward&&!CanReadOlder(d,*previous))return false;
   if(d.compatibility==SchemaCompatibility::Forward&&!CanReadNewer(*previous,d))return false;
   if(d.compatibility==SchemaCompatibility::Full&&(!CanReadOlder(d,*previous)||!CanReadNewer(*previous,d)))return false;
  }
  for(const auto&[type,items]:entries_){if(type==std::type_index(typeid(T)))continue;for(const auto&[v,e]:items){(void)v;if(e.descriptor.name==d.name)return false;}}
  for(const auto&[type,name]:typeNames_)if(type!=std::type_index(typeid(T))&&name==d.name)return false;
  for(const auto&[key,archived]:archived_){(void)key;if(archived.name==d.name&&archived.owner!=d.owner)return false;}
  if(schemaJournal_){
   auto key=std::make_pair(d.name,d.version);auto old=archived_.find(key);
   if(old!=archived_.end()){if(EncodeDescriptor(old->second)!=EncodeDescriptor(d))return false;}
   else{auto bytes=EncodeDescriptor(d);if(bytes.empty()||schemaJournal_->AppendDetailed("SchemaDescriptor",bytes)!=JournalAppendStatus::Committed)return false;archived_.emplace(std::move(key),d);}
  }
  const auto schemaVersion=d.version;Entry e{std::move(d),[version=schemaVersion](const void*p,std::string&error){if constexpr(requires(const T&value,std::uint32_t v,std::string&message){EventSchema<T>::Validate(value,v,message);})return EventSchema<T>::Validate(*static_cast<const T*>(p),version,error);else return EventSchema<T>::Validate(*static_cast<const T*>(p),error);}};
  typeNames_[std::type_index(typeid(T))]=e.descriptor.name;versions.emplace(e.descriptor.version,std::move(e));return true;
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
  std::scoped_lock lock(mutex_);auto type=std::type_index(typeid(T));auto i=entries_.find(type);
  if(i!=entries_.end()){auto x=i->second.find(v);if(x!=i->second.end())return x->second.descriptor;}
  auto name=typeNames_.find(type);if(name==typeNames_.end())return{};
  auto archived=archived_.find({name->second,v});return archived==archived_.end()?std::optional<EventSchemaDescriptor>{}:archived->second;
 }
 template<class T>std::optional<EventSchemaDescriptor>Descriptor(std::uint32_t v=EventSchema<T>::Version)const{return Find<T>(v);}
 template<class T>bool ConsumerAllowed(std::uint32_t version,std::string_view consumer)const{auto d=Descriptor<T>(version);if(!d)return false;if(d->allowedConsumers.empty())return true;return std::find(d->allowedConsumers.begin(),d->allowedConsumers.end(),consumer)!=d->allowedConsumers.end();}
 std::optional<EventSchemaDescriptor>Find(std::string_view name,std::uint32_t version)const{std::scoped_lock lock(mutex_);auto i=archived_.find({std::string(name),version});if(i!=archived_.end())return i->second;for(const auto&[type,versions]:entries_){(void)type;auto v=versions.find(version);if(v!=versions.end()&&v->second.descriptor.name==name)return v->second.descriptor;}return{};}
 std::optional<EventSchemaDescriptor>Find(std::string_view name)const{
  std::scoped_lock lock(mutex_);std::optional<EventSchemaDescriptor>found;
  for(const auto&[type,versions]:entries_){(void)type;if(!versions.empty()&&versions.rbegin()->second.descriptor.name==name)found=versions.rbegin()->second.descriptor;}
  for(const auto&[key,d]:archived_){(void)key;if(d.name==name&&(!found||d.version>found->version))found=d;}
  return found;
 }
 std::vector<EventSchemaDescriptor>Snapshot()const{
  auto all=SnapshotAll();std::map<std::string,EventSchemaDescriptor>latest;
  for(const auto&d:all){auto i=latest.find(d.name);if(i==latest.end()||d.version>i->second.version)latest[d.name]=d;}
  std::vector<EventSchemaDescriptor>out;for(auto&[name,d]:latest){(void)name;out.push_back(std::move(d));}return out;
 }
 std::vector<EventSchemaDescriptor>SnapshotAll()const{
  std::scoped_lock lock(mutex_);std::map<std::pair<std::string,std::uint32_t>,EventSchemaDescriptor>all=archived_;
  for(const auto&[type,versions]:entries_){(void)type;for(const auto&[version,entry]:versions){(void)version;all[{entry.descriptor.name,entry.descriptor.version}]=entry.descriptor;}}
  std::vector<EventSchemaDescriptor>out;for(auto&[key,d]:all){(void)key;out.push_back(std::move(d));}
  return out;
 }
 template<class T>bool Compatible(std::uint32_t producer,std::uint32_t consumer)const{
  if(producer==consumer)return true;std::scoped_lock lock(mutex_);auto type=std::type_index(typeid(T));auto name=typeNames_.find(type);if(name==typeNames_.end())return false;
  auto findDescriptor=[&](std::uint32_t version)->const EventSchemaDescriptor*{
   auto local=entries_.find(type);if(local!=entries_.end()){auto v=local->second.find(version);if(v!=local->second.end())return &v->second.descriptor;}
   auto archived=archived_.find({name->second,version});return archived==archived_.end()?nullptr:&archived->second;
  };
  const auto*p=findDescriptor(producer);const auto*c=findDescriptor(consumer);if(!p||!c)return false;
  if(producer>consumer){if(p->compatibility!=SchemaCompatibility::Forward&&p->compatibility!=SchemaCompatibility::Full)return false;return CanReadNewer(*c,*p);}
  if(c->compatibility!=SchemaCompatibility::Backward&&c->compatibility!=SchemaCompatibility::Full)return false;
  return CanReadOlder(*c,*p);
 }
private:
 static void Put(std::vector<std::byte>&out,std::uint64_t value,unsigned bytes){for(unsigned i=0;i<bytes;++i)out.push_back(static_cast<std::byte>((value>>(i*8))&255));}
 static bool PutString(std::vector<std::byte>&out,const std::string&value){if(value.size()>65535)return false;Put(out,value.size(),4);for(unsigned char ch:value)out.push_back(static_cast<std::byte>(ch));return true;}
 static bool Get(std::span<const std::byte>in,std::size_t&pos,std::uint64_t&value,unsigned bytes){if(pos+bytes>in.size())return false;value=0;for(unsigned i=0;i<bytes;++i)value|=static_cast<std::uint64_t>(std::to_integer<unsigned char>(in[pos++]))<<(8*i);return true;}
 static bool GetString(std::span<const std::byte>in,std::size_t&pos,std::string&value){std::uint64_t n;if(!Get(in,pos,n,4)||n>65535||n>in.size()-pos)return false;value.assign(reinterpret_cast<const char*>(in.data()+pos),static_cast<std::size_t>(n));pos+=static_cast<std::size_t>(n);return true;}
 static std::vector<std::byte>EncodeDescriptor(const EventSchemaDescriptor&d){
  std::vector<std::byte>out;if(!PutString(out,d.name)||!PutString(out,d.owner))return{};
  Put(out,d.version,4);Put(out,static_cast<unsigned>(d.compatibility),1);Put(out,static_cast<unsigned>(d.classification),1);Put(out,d.maxPayloadBytes,8);Put(out,d.durable?1:0,1);Put(out,d.retentionDays,4);Put(out,d.fields.size(),4);
  for(const auto&f:d.fields){if(!PutString(out,f.name)||!PutString(out,f.type)||!PutString(out,f.defaultValue)||!PutString(out,f.minimum)||!PutString(out,f.maximum))return{};Put(out,f.required?1:0,1);Put(out,f.hasDefault?1:0,1);Put(out,f.enumValues.size(),4);for(const auto&v:f.enumValues)if(!PutString(out,v))return{};}
  Put(out,0x32534745,4);Put(out,static_cast<unsigned>(d.deletionPolicy),1);Put(out,d.allowedConsumers.size(),4);for(const auto&consumer:d.allowedConsumers)if(!PutString(out,consumer))return{};Put(out,d.fields.size(),4);for(const auto&field:d.fields){Put(out,static_cast<unsigned>(field.classification),1);Put(out,field.retentionDays,4);}Put(out,d.maxContextBytes,4);
  return out;
 }
 static bool DecodeDescriptor(std::span<const std::byte>in,EventSchemaDescriptor&d){
  constexpr std::size_t maxDescriptorBytes=4u*1024u*1024u;
  std::size_t p=0;std::uint64_t version,compat,classification,maxBytes,durable,retention,count;
  if(!GetString(in,p,d.name)||!GetString(in,p,d.owner)||d.name.size()>512||d.owner.size()>65535)return false;
  std::size_t metadataBytes=d.name.size()+d.owner.size();
  const auto account=[&](std::size_t n){if(n>maxDescriptorBytes-metadataBytes)return false;metadataBytes+=n;return true;};if(!account(64))return false;
  if(!Get(in,p,version,4)||!Get(in,p,compat,1)||!Get(in,p,classification,1)||!Get(in,p,maxBytes,8)||!Get(in,p,durable,1)||!Get(in,p,retention,4)||!Get(in,p,count,4)||
     version>UINT32_MAX||maxBytes>64u*1024u*1024u||durable>1||retention>UINT32_MAX||count>8192)return false;
  d.version=static_cast<std::uint32_t>(version);d.compatibility=static_cast<SchemaCompatibility>(compat);d.classification=static_cast<DataClassification>(classification);d.maxPayloadBytes=static_cast<std::size_t>(maxBytes);d.durable=durable!=0;d.retentionDays=static_cast<std::uint32_t>(retention);
  d.fields.clear();d.fields.reserve(static_cast<std::size_t>(count));
  for(std::uint64_t i=0;i<count;++i){
   EventSchemaField f;std::uint64_t required,hasDefault,enums;
   if(!GetString(in,p,f.name)||!GetString(in,p,f.type)||!GetString(in,p,f.defaultValue)||!GetString(in,p,f.minimum)||!GetString(in,p,f.maximum)||
      !account(31)||!account(f.name.size())||!account(f.type.size())||!account(f.defaultValue.size())||!account(f.minimum.size())||!account(f.maximum.size())||
      !Get(in,p,required,1)||!Get(in,p,hasDefault,1)||!Get(in,p,enums,4)||required>1||hasDefault>1||enums>4096)return false;
   f.required=required!=0;f.hasDefault=hasDefault!=0;
   for(std::uint64_t j=0;j<enums;++j){std::string value;if(!GetString(in,p,value)||!account(4)||!account(value.size()))return false;f.enumValues.push_back(std::move(value));}
   d.fields.push_back(std::move(f));
  }
  if(p<in.size()){
   std::uint64_t marker,deletion,consumers,fieldCount;
   if(!Get(in,p,marker,4)||(marker!=0x31534745&&marker!=0x32534745)||!Get(in,p,deletion,1)||deletion>2||!Get(in,p,consumers,4)||consumers>4096)return false;
   d.deletionPolicy=static_cast<EventDeletionPolicy>(deletion);
   for(std::uint64_t i=0;i<consumers;++i){std::string consumer;if(!GetString(in,p,consumer)||consumer.size()>256||!account(4)||!account(consumer.size()))return false;d.allowedConsumers.push_back(std::move(consumer));}
   if(!Get(in,p,fieldCount,4)||fieldCount!=d.fields.size())return false;
   for(auto&field:d.fields){std::uint64_t fieldClass,fieldRetention;if(!Get(in,p,fieldClass,1)||fieldClass>3||!Get(in,p,fieldRetention,4)||fieldRetention>UINT32_MAX)return false;field.classification=static_cast<DataClassification>(fieldClass);field.retentionDays=static_cast<std::uint32_t>(fieldRetention);}
   if(marker==0x32534745){std::uint64_t contextBytes;if(!Get(in,p,contextBytes,4)||contextBytes>1024*1024)return false;d.maxContextBytes=static_cast<std::size_t>(contextBytes);}
  }
  return p==in.size()&&d.Valid();
 }
 mutable std::mutex mutex_;
 std::unordered_map<std::type_index,std::map<std::uint32_t,Entry>>entries_;
 std::unique_ptr<EventJournal>schemaJournal_;
 std::unordered_map<std::type_index,std::string>typeNames_;
 std::map<std::pair<std::string,std::uint32_t>,EventSchemaDescriptor>archived_;
};
} // namespace GPlatform::Events
