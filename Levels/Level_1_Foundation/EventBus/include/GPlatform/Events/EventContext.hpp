#pragma once
#include "EventId.hpp"
#include "EventPriority.hpp"
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
namespace GPlatform::Events {
enum class DataClassification : std::uint8_t {Public,Internal,Confidential,Restricted};
struct EventContext {
 EventId id=NextEventId();std::chrono::system_clock::time_point createdAt=std::chrono::system_clock::now();
 std::chrono::steady_clock::time_point publishedAt{};std::chrono::system_clock::time_point publishedAtUtc{};
 std::uint64_t correlationId=0,traceId=0;EventId causationId{};std::uint64_t sequence=0;std::uint32_t schemaVersion=1;
 std::string eventType,source,producerId,channel,tenantId,workspaceId,partitionKey,idempotencyKey;
 std::string traceIdHex,spanId,parentSpanId;std::uint8_t traceFlags=0,priority=static_cast<std::uint8_t>(EventPriority::Normal);
 DataClassification classification=DataClassification::Internal;std::string projectId;
 std::size_t MetadataBytes()const noexcept{
  std::size_t total=0;const auto add=[&](const std::string&v){if(v.size()>static_cast<std::size_t>(-1)-total)return false;total+=v.size();return true;};
  return add(eventType)&&add(source)&&add(producerId)&&add(channel)&&add(tenantId)&&add(workspaceId)&&add(projectId)&&add(partitionKey)&&add(idempotencyKey)&&add(traceIdHex)&&add(spanId)&&add(parentSpanId)?total:static_cast<std::size_t>(-1);
 }
 bool Validate(std::string& error,bool requireSource=false)const{
  if(!id){error="event id is required";return false;}if(!schemaVersion){error="schema version must be positive";return false;}
  if(requireSource&&source.empty()){error="event source is required";return false;}
  const auto bounded=[](const std::string& v,std::size_t max){return v.size()<=max&&v.find('\0')==std::string::npos;};
  if(!bounded(eventType,512)||!bounded(source,1024)||!bounded(producerId,256)||!bounded(channel,256)||!bounded(tenantId,256)||!bounded(workspaceId,256)||!bounded(projectId,256)||!bounded(partitionKey,512)||!bounded(idempotencyKey,512)){error="event context metadata exceeds its declared field limit";return false;}
  const auto hex=[](const std::string& v){return v.find_first_not_of("0123456789abcdefABCDEF")==std::string::npos;};
  if(!traceIdHex.empty()&&(traceIdHex.size()!=32||spanId.size()!=16||!hex(traceIdHex)||!hex(spanId))){error="trace and span identifiers are invalid";return false;}
  if(traceIdHex.empty()&&!spanId.empty()){error="span identifier cannot be supplied without a trace identifier";return false;}
  if(!parentSpanId.empty()&&(parentSpanId.size()!=16||!hex(parentSpanId))){error="parent span identifier is invalid";return false;}
  if(MetadataBytes()>64*1024){error="event context metadata exceeds the global 64 KiB safety limit";return false;}if(priority>static_cast<std::uint8_t>(EventPriority::Background)||static_cast<unsigned>(classification)>static_cast<unsigned>(DataClassification::Restricted)){error="event priority or data classification is invalid";return false;}return true;
 }
 void MarkPublished(){if(publishedAt.time_since_epoch().count()==0)publishedAt=std::chrono::steady_clock::now();if(publishedAtUtc.time_since_epoch().count()==0)publishedAtUtc=std::chrono::system_clock::now();}
};
}