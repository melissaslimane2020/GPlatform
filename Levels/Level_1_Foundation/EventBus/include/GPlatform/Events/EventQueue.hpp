#pragma once
#include "EventQueuePolicy.hpp"
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
namespace GPlatform::Events {
struct EventQueueMetricsSnapshot {
 std::size_t depth=0,capacity=0,highWatermark=0;
 std::uint64_t accepted=0,rejected=0,dropped=0,blockedProducers=0;
 bool closed=false;
};
class EventQueue final {
public:
 explicit EventQueue(EventQueuePolicy={});
 bool Push(std::function<void()>);
 bool WaitPop(std::function<void()>&);
 void Close(bool drain=true) noexcept;
 std::size_t Size() const noexcept;
 EventQueueMetricsSnapshot Metrics() const noexcept;
private:
 mutable std::mutex mutex_;
 std::condition_variable ready_,space_;
 std::deque<std::function<void()>> tasks_;
 EventQueuePolicy policy_;
 std::uint64_t accepted_=0,rejected_=0,dropped_=0,blockedProducers_=0;
 std::size_t highWatermark_=0;
 bool closed_=false;
};
}
