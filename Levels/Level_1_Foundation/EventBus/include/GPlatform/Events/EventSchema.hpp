#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <type_traits>
#include <typeinfo>
namespace GPlatform::Events {
enum class SchemaCompatibility { Strict, Backward, Forward, Full };
enum class DataClassification { Public, Internal, Confidential, Restricted };
struct EventSchemaDescriptor {
 std::string name,owner;
 std::uint32_t version=1;
 SchemaCompatibility compatibility=SchemaCompatibility::Strict;
 DataClassification classification=DataClassification::Internal;
 std::size_t maxPayloadBytes=1024*1024;
 bool durable=false;
 std::uint32_t retentionDays=0;
 bool Valid()const noexcept {
  return !name.empty()&&!owner.empty()&&version>0&&maxPayloadBytes>0&&
   static_cast<unsigned>(compatibility)<=static_cast<unsigned>(SchemaCompatibility::Full)&&
   static_cast<unsigned>(classification)<=static_cast<unsigned>(DataClassification::Restricted);
 }
};
template<class T>struct EventSchema {
 static constexpr std::uint32_t Version=1;
 static EventSchemaDescriptor Descriptor(){return{typeid(T).name(),"unassigned",Version};}
 static bool Validate(const T&,std::string&){return true;}
};
template<class T>concept EventType=std::is_object_v<T>&&std::is_destructible_v<T>;
} // namespace GPlatform::Events
