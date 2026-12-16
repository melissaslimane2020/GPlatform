#pragma once
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
namespace GPlatform::Events {
using RetryTaskId = std::uint64_t;
struct EventRetrySchedulerSnapshot { std::size_t pending=0; std::uint64_t executed=0, failed=0; bool running=false, stopping=false; };
class EventRetryScheduler final {
public:
 using Task=std::function<void()>;
 EventRetryScheduler(); ~EventRetryScheduler();
 EventRetryScheduler(const EventRetryScheduler&)=delete;
 EventRetryScheduler& operator=(const EventRetryScheduler&)=delete;
 RetryTaskId Schedule(std::chrono::milliseconds delay, Task task);
 bool Cancel(RetryTaskId id) noexcept;
 void Shutdown(bool executePending=false) noexcept;
 EventRetrySchedulerSnapshot Snapshot() const noexcept;
private:
 struct State;
 static void Worker(const std::shared_ptr<State>& state);
 std::shared_ptr<State> state_;
};
} // namespace GPlatform::Events
