#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>
namespace Engine {
struct RuntimeSubsystemMetrics {
 std::string subsystem;
 std::uint64_t initialize_calls{},initialize_failures{},initialize_total_ns{},initialize_max_ns{};
 std::uint64_t update_calls{},update_failures{},update_total_ns{},update_max_ns{};
 std::uint64_t shutdown_calls{},shutdown_total_ns{},shutdown_max_ns{};
};
struct RuntimeObservationEvent {std::uint64_t sequence{},monotonic_time_ns{};std::string category,subsystem,message;};
struct RuntimeObservabilitySnapshot {
 std::string engine_state{"created"};std::uint64_t tick_count{},ticks_observed{},total_tick_ns{},last_tick_ns{},max_tick_ns{},dropped_events{};
 std::vector<RuntimeSubsystemMetrics> subsystems;std::vector<RuntimeObservationEvent> events;
};
class RuntimeObservability {
 mutable std::mutex mutex_;std::map<std::string,RuntimeSubsystemMetrics,std::less<>> subsystems_;
 std::deque<RuntimeObservationEvent> events_;std::size_t event_capacity_;std::uint64_t next_sequence_{1},dropped_events_{};
 std::string engine_state_{"created"};std::uint64_t tick_count_{},ticks_observed_{},total_tick_ns_{},last_tick_ns_{},max_tick_ns_{};
 static std::string bounded(std::string_view,std::size_t);
 void append_event_locked(std::string_view,std::string_view,std::string_view);
 static void add_duration(std::uint64_t&,std::uint64_t&,std::uint64_t);
public:
 explicit RuntimeObservability(std::size_t event_capacity=256);
 void set_engine_state(std::string_view);void set_tick_count(std::uint64_t);
 void record_event(std::string_view,std::string_view,std::string_view);
 void record_initialize(std::string_view,std::uint64_t,bool);
 void record_update(std::string_view,std::uint64_t,bool);
 void record_shutdown(std::string_view,std::uint64_t);
 void record_tick(std::uint64_t,std::uint64_t);
 RuntimeObservabilitySnapshot snapshot()const;void reset();
};
}
