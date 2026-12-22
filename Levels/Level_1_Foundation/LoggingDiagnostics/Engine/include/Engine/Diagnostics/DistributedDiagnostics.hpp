#pragma once
#include "Engine/Core/Error.hpp"
#include "Engine/Events/DistributedEventNode.hpp"
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>
namespace Engine {
struct TraceContext {
 std::string trace_id,span_id,parent_span_id;bool sampled{true};
 static Result<TraceContext> create_root();
 static Result<TraceContext> create_child(const TraceContext& parent);
 std::string traceparent()const;
 static Result<TraceContext> parse_traceparent(std::string_view value);
 bool valid()const noexcept;
};
class TraceContextScope {
 TraceContext previous_;bool had_previous_{false};
public:
 explicit TraceContextScope(TraceContext context);
 ~TraceContextScope();
 TraceContextScope(const TraceContextScope&)=delete;
 TraceContextScope& operator=(const TraceContextScope&)=delete;
 static TraceContext current();
};
enum class DiagnosticSeverity:std::uint8_t {Trace,Debug,Info,Warning,Error,Critical};
struct DistributedDiagnosticRecord {
 std::uint64_t timestamp_ns{};
 DiagnosticSeverity severity{DiagnosticSeverity::Info};
 std::string source_node,subsystem,message,traceparent;
};
class DistributedDiagnostics {
 struct State {mutable std::mutex mutex;std::deque<DistributedDiagnosticRecord> records;std::size_t capacity{4096};std::uint64_t dropped{0};};
 DistributedEventNode& node_;std::string topic_;std::shared_ptr<State> state_;
 static Result<DistributedDiagnosticRecord> decode(std::span<const std::uint8_t>);
public:
 static Result<std::vector<std::uint8_t>> encode(const DistributedDiagnosticRecord&);
 explicit DistributedDiagnostics(DistributedEventNode& node,std::string topic="engine.diagnostics",std::size_t capacity=4096);
 Result<void> subscribe();
 Result<void> publish(const std::string& host,std::uint16_t port,DistributedDiagnosticRecord record,std::uint64_t idempotency_key);
 std::vector<DistributedDiagnosticRecord> snapshot()const;
 std::vector<DistributedDiagnosticRecord> find_trace(std::string_view trace_id)const;
 std::uint64_t dropped_records()const;
};
}
