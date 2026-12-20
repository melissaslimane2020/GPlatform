#pragma once
#include "EventContext.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <type_traits>
#include <typeinfo>
namespace GPlatform::Events {
enum class SchemaCompatibility {Strict,Backward,Forward,Full};
struct EventSchemaDescriptor {std::string name,owner;std::uint32_t version=1;SchemaCompatibility compatibility=SchemaCompatibility::Strict;DataClassification classification=DataClassification::Internal;std::size_t maxPayloadBytes=1024*1024;bool durable=false;std::uint32_t retentionDays=0;
 bool Valid()const noexcept{return !name.empty()&&!owner.empty()&&version>0&&maxPayloadBytes>0&&maxPayloadBytes<=64u*1024u*1024u&&static_cast<unsigned>(compatibility)<=3&&static_cast<unsigned>(classification)<=3&&name!="unassigned"&&(!durable||retentionDays>0);}};
template<class T>struct EventSchema {static constexpr std::uint32_t Version=1;static EventSchemaDescriptor Descriptor(){return{"unassigned","unassigned",Version,SchemaCompatibility::Strict,DataClassification::Internal,1024*1024,false,0};}static bool Validate(const T&,std::string&){return true;}};
template<class T>concept EventType=std::is_object_v<T>&&std::is_destructible_v<T>;
}