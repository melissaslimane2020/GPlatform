#pragma once
#include "EventContext.hpp"
#include "EventDeliveryExecutor.hpp"
#include "EventMetrics.hpp"
#include "EventQueue.hpp"
#include "EventResult.hpp"
#include <cstddef>
#include <cstdint>
namespace GPlatform::Events {
enum class EventBusState{Created,Running,Stopping,Stopped};
enum class EventShutdownStatus{Stopped,TimedOut,ReentrantCall,InvalidTimeout};
struct EventDurableReplayReport{std::size_t examined=0,matched=0,delivered=0,failed=0,remaining=0;};
struct EventDurableReceipt{EventId eventId{};bool persisted=false;EventDeliveryReceipt delivery{};explicit operator bool()const noexcept{return persisted;}};
struct EventConsumerMetricsSnapshot{std::size_t inFlight=0,pending=0;std::uint64_t delivered=0,failed=0,admissionRejected=0,slowCallbacks=0;};
struct EventBusSnapshot{EventBusState state=EventBusState::Created;EventMetricsSnapshot metrics{};EventQueueMetricsSnapshot queueMetrics{};std::size_t subscriptions=0,queued=0,workers=0,historyRecords=0;};
}
