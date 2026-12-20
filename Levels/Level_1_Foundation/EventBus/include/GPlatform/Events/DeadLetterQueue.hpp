#pragma once
#include "EventId.hpp"
#include "EventContext.hpp"
#include "EventRetryPolicy.hpp"
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>
#include <utility>
namespace GPlatform::Events {
struct DeadLetter {
 EventId id;
 std::string type,reason;
 std::uint32_t attempts=0;
 std::chrono::system_clock::time_point failedAt=std::chrono::system_clock::now();
 std::vector<std::byte> payload;
 std::string source;
 std::uint32_t schemaVersion=1;
 std::string tenantId,workspaceId,projectId,partitionKey;
 std::uint64_t traceId=0,correlationId=0;
 std::string traceIdHex,spanId,parentSpanId,failureCategory;
 DataClassification classification=DataClassification::Internal;
 EventRetryPolicy retryPolicy{};
 bool payloadRedacted=false;
 std::uint64_t originalPayloadBytes=0;
};
inline DeadLetter MakeDeadLetter(EventContext context,std::string reason,std::uint32_t attempts,
 std::vector<std::byte> payload,std::string failureCategory={},EventRetryPolicy retryPolicy={}) {
 DeadLetter d;d.id=context.id;d.type=context.eventType;d.reason=std::move(reason);d.attempts=attempts;
 d.failedAt=std::chrono::system_clock::now();d.payload=std::move(payload);d.source=std::move(context.source);
 d.schemaVersion=context.schemaVersion;d.tenantId=std::move(context.tenantId);d.workspaceId=std::move(context.workspaceId);
 d.projectId=std::move(context.projectId);d.partitionKey=std::move(context.partitionKey);d.traceId=context.traceId;
 d.correlationId=context.correlationId;d.traceIdHex=std::move(context.traceIdHex);d.spanId=std::move(context.spanId);
 d.parentSpanId=std::move(context.parentSpanId);d.classification=context.classification;
 d.failureCategory=std::move(failureCategory);d.retryPolicy=retryPolicy;return d;
}
class DeadLetterQueue final {
public:
 explicit DeadLetterQueue(std::size_t c=1024):capacity_(c){}
 bool Push(DeadLetter);std::vector<DeadLetter>Snapshot()const;bool Erase(EventId);std::size_t Size()const noexcept;
private:mutable std::mutex m_;std::vector<DeadLetter>items_;std::size_t capacity_;
};
}