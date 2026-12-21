#pragma once
#include "EventQueuePolicy.hpp"
#include "EventMetrics.hpp"
#include "EventPriority.hpp"
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <iterator>
#include <mutex>
namespace GPlatform::Events {
enum class QueuePushStatus{Accepted,Full,TimedOut,Closed};
struct EventQueueMetricsSnapshot{std::size_t depth=0,capacity=0,highWatermark=0,criticalDepth=0;std::uint64_t accepted=0,rejected=0,dropped=0,blockedProducers=0;bool closed=false;EventLatencyHistogramSnapshot enqueueToDispatch{};std::uint64_t oldestEventAgeMicros=0;};
class EventQueue final{
public:
 explicit EventQueue(EventQueuePolicy={});
 bool Push(std::function<void()>);
 bool Push(std::function<void()>,EventPriority);
 QueuePushStatus PushFor(std::function<void()>,std::chrono::milliseconds,bool critical=false,std::size_t*dropped=nullptr);
 QueuePushStatus PushFor(std::function<void()>,std::chrono::milliseconds,EventPriority,std::size_t*dropped=nullptr);
 bool WaitPop(std::function<void()>&);
 std::size_t Close(bool drain=true)noexcept;std::size_t Size()const noexcept;EventQueueMetricsSnapshot Metrics()const noexcept;
private:
 struct Entry{std::function<void()>task;EventPriority priority=EventPriority::Normal;std::chrono::steady_clock::time_point enqueuedAt=std::chrono::steady_clock::now();};
 mutable std::mutex mutex_;std::condition_variable ready_,space_;std::deque<Entry>tasks_;EventQueuePolicy policy_;std::uint64_t accepted_=0,rejected_=0,dropped_=0,blockedProducers_=0;std::size_t highWatermark_=0;bool closed_=false;EventLatencyHistogram enqueueToDispatch_;
};
}
