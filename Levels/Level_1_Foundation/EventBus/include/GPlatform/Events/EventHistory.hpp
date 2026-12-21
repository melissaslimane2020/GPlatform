#pragma once
#include "EventContext.hpp"
#include "EventResult.hpp"
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>
namespace GPlatform::Events {
struct EventHistoryRecord{EventContext context;EventStatus status=EventStatus::Delivered;std::size_t delivered=0;std::string reason;bool redacted=false;};
struct EventHistoryFilter{EventId eventId{};std::string eventType,source,tenantId,workspaceId,channel,traceIdHex;std::uint64_t correlationId=0,afterSequence=0;std::optional<EventStatus> status;std::size_t limit=100;};
// Bounded in-memory diagnostics only. Durable audit records are written through EventAuditSink.
class EventHistory final{
public:
 explicit EventHistory(std::size_t capacity=4096):capacity_(capacity){}
 void Append(EventHistoryRecord r){
  if(r.reason.size()>4096)r.reason.resize(4096);const auto classification=static_cast<unsigned>(r.context.classification);
  if(classification>=static_cast<unsigned>(DataClassification::Confidential)){
   r.context.source.clear();r.context.producerId.clear();r.context.idempotencyKey.clear();
   r.context.traceIdHex.clear();r.context.spanId.clear();r.context.parentSpanId.clear();
   r.context.correlationId=0;r.context.causationId={};r.reason="redacted by event classification policy";r.redacted=true;
  }
  if(classification>=static_cast<unsigned>(DataClassification::Restricted)){
   r.context.tenantId.clear();r.context.workspaceId.clear();r.context.projectId.clear();
   r.context.partitionKey.clear();r.context.channel.clear();
  }
  std::scoped_lock lock(mutex_);if(!capacity_)return;if(records_.size()==capacity_)records_.erase(records_.begin());records_.push_back(std::move(r));
 }
 std::vector<EventHistoryRecord> Query(const EventHistoryFilter&f={})const{
  std::scoped_lock lock(mutex_);std::vector<EventHistoryRecord>out;
  for(auto i=records_.rbegin();i!=records_.rend()&&out.size()<f.limit;++i){const auto&c=i->context;
   if((f.eventId&&c.id!=f.eventId)||(!f.eventType.empty()&&c.eventType!=f.eventType)||(!f.source.empty()&&c.source!=f.source)||
      (!f.tenantId.empty()&&c.tenantId!=f.tenantId)||(!f.workspaceId.empty()&&c.workspaceId!=f.workspaceId)||
      (!f.channel.empty()&&c.channel!=f.channel)||(!f.traceIdHex.empty()&&c.traceIdHex!=f.traceIdHex)||
      (f.correlationId&&c.correlationId!=f.correlationId)||(f.afterSequence&&c.sequence<=f.afterSequence)||(f.status&&i->status!=*f.status))continue;
   out.push_back(*i);
  }return out;
 }
 std::size_t Size()const noexcept{std::scoped_lock lock(mutex_);return records_.size();}
private:std::size_t capacity_;mutable std::mutex mutex_;std::vector<EventHistoryRecord>records_;
};
}
