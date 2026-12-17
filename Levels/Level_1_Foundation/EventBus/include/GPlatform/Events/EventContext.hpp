#pragma once
#include "EventId.hpp"
#include <chrono>
#include <cstdint>
#include <string>
namespace GPlatform::Events {struct EventContext{EventId id=NextEventId();std::chrono::steady_clock::time_point publishedAt=std::chrono::steady_clock::now();std::uint64_t correlationId=0,traceId=0;std::string source,channel;std::string traceIdHex,spanId,parentSpanId;std::uint8_t traceFlags=0;};}
