#pragma once
#include "EventFailureHandler.hpp"
#include "EventRetryPolicy.hpp"
#include "EventRetryScheduler.hpp"
#include "EventResult.hpp"
#include <functional>
#include <string>
namespace GPlatform::Events {
struct EventDeliveryReceipt {
 RetryTaskId taskId=0;
 EventId eventId{};
 std::uint32_t attemptsScheduled=0;
};
class EventDeliveryExecutor final {
public:
 using Delivery=std::function<EventResult()>;
 using Completion=std::function<void(const EventResult&,std::uint32_t)>;
 explicit EventDeliveryExecutor(EventFailureHandler& failures) noexcept : failures_(failures) {}
 EventDeliveryExecutor(const EventDeliveryExecutor&)=delete;
 EventDeliveryExecutor& operator=(const EventDeliveryExecutor&)=delete;
 // Delivery is invoked at most maxAttempts times. Only rejected/failed results retry.
 // Completion is called once after success or exhaustion; callback exceptions are contained.
 EventDeliveryReceipt Submit(EventId id, std::string type, Delivery delivery,
                             EventRetryPolicy policy, Completion completion={});
 void Shutdown() noexcept { scheduler_.Shutdown(false); }
 EventRetrySchedulerSnapshot Snapshot() const noexcept { return scheduler_.Snapshot(); }
private:
 EventRetryScheduler scheduler_;
 EventFailureHandler& failures_;
};
} // namespace GPlatform::Events
