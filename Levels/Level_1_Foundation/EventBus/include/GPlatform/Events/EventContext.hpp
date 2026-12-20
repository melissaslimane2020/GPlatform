#pragma once
#include "EventId.hpp"
#include <chrono>
#include <cstdint>
#include <string>
namespace GPlatform::Events {
struct EventContext {
 EventId id=NextEventId();
 std::chrono::system_clock::time_point createdAt=std::chrono::system_clock::now();
 std::chrono::steady_clock::time_point publishedAt=std::chrono::steady_clock::now();
 std::uint64_t correlationId=0,traceId=0;
 EventId causationId{};
 std::string source,channel,tenantId,workspaceId,partitionKey,idempotencyKey;
 std::string traceIdHex,spanId,parentSpanId;
 std::uint8_t traceFlags=0;
 std::uint32_t schemaVersion=1;
 std::uint8_t priority=0;
};
} // namespace GPlatform::Events
