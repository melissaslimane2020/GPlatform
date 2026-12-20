#pragma once
#include "EventContext.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <type_traits>
#include <vector>
namespace GPlatform::Events {
enum class SchemaCompatibility {Strict,Backward,Forward,Full};
enum class EventDeletionPolicy : std::uint8_t {Retain,DeleteOnRequest,DeleteAfterRetention};
struct EventSchemaField {
 std::string name;
 std::string type;
 bool required=true;
 bool hasDefault=false;
 std::string defaultValue;
 std::vector<std::string> enumValues;
 std::string minimum;
 std::string maximum;
 DataClassification classification=DataClassification::Internal;
 std::uint32_t retentionDays=0;
 bool Valid()const noexcept{return !name.empty()&&!type.empty()&&name.size()<=65535&&type.size()<=65535&&defaultValue.size()<=65535&&minimum.size()<=65535&&maximum.size()<=65535&&enumValues.size()<=65536&&static_cast<unsigned>(classification)<=3&&name.find('\0')==std::string::npos&&type.find('\0')==std::string::npos&&defaultValue.find('\0')==std::string::npos&&minimum.find('\0')==std::string::npos&&maximum.find('\0')==std::string::npos&&std::all_of(enumValues.begin(),enumValues.end(),[](const auto&v){return v.size()<=65535&&v.find('\0')==std::string::npos;});}
};
struct EventSchemaDescriptor {
 std::string name,owner;
 std::uint32_t version=1;
 SchemaCompatibility compatibility=SchemaCompatibility::Strict;
 DataClassification classification=DataClassification::Internal;
 std::size_t maxPayloadBytes=1024*1024;
 bool durable=false;
 std::uint32_t retentionDays=0;
 std::vector<EventSchemaField> fields;
 EventDeletionPolicy deletionPolicy=EventDeletionPolicy::Retain;
 std::vector<std::string> allowedConsumers;
 std::size_t maxContextBytes=16*1024;
 bool Valid()const noexcept{
  constexpr std::size_t maxDescriptorBytes=4u*1024u*1024u;
  if(name.empty()||owner.empty()||name.size()>512||owner.size()>65535||name.find('\0')!=std::string::npos||owner.find('\0')!=std::string::npos||fields.size()>8192||version==0||maxPayloadBytes==0||maxPayloadBytes>64u*1024u*1024u||
     static_cast<unsigned>(compatibility)>3||static_cast<unsigned>(classification)>3||static_cast<unsigned>(deletionPolicy)>2||allowedConsumers.size()>4096||maxContextBytes==0||maxContextBytes>1024*1024||
     name=="unassigned"||owner=="unassigned"||(durable&&retentionDays==0)||(static_cast<unsigned>(classification)>=static_cast<unsigned>(DataClassification::Confidential)&&allowedConsumers.empty()))return false;
  std::size_t metadataBytes=name.size()+owner.size();if(!account(64))return false;
  const auto account=[&](std::size_t n){if(n>maxDescriptorBytes-metadataBytes)return false;metadataBytes+=n;return true;};
  for(std::size_t i=0;i<fields.size();++i){
   const auto&field=fields[i];
   if(!field.Valid()||static_cast<unsigned>(field.classification)>static_cast<unsigned>(classification)||(field.retentionDays&&deletionPolicy!=EventDeletionPolicy::DeleteAfterRetention)||field.enumValues.size()>4096)return false;
   if(!account(31)||!account(field.name.size())||!account(field.type.size())||!account(field.defaultValue.size())||!account(field.minimum.size())||!account(field.maximum.size()))return false;
   for(const auto&value:field.enumValues)if(!account(4)||!account(value.size()))return false;
   for(std::size_t j=0;j<i;++j)if(field.name==fields[j].name)return false;
  }
  for(std::size_t i=0;i<allowedConsumers.size();++i){if(allowedConsumers[i].empty()||allowedConsumers[i].size()>256||allowedConsumers[i].find('\0')!=std::string::npos||!account(4)||!account(allowedConsumers[i].size()))return false;for(std::size_t j=0;j<i;++j)if(allowedConsumers[i]==allowedConsumers[j])return false;}
  if(deletionPolicy==EventDeletionPolicy::DeleteAfterRetention&&retentionDays==0)return false;
  return true;
 }
};
template<class T>struct EventSchema {
 static constexpr std::uint32_t Version=1;
 static EventSchemaDescriptor Descriptor(){return{"unassigned","unassigned",Version,SchemaCompatibility::Strict,DataClassification::Internal,1024*1024,false,0};}
 static bool Validate(const T&,std::string&){return true;}
};
template<class T>concept EventType=std::is_object_v<T>&&std::is_destructible_v<T>;
} // namespace GPlatform::Events
