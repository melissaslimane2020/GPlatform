#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>
namespace Engine {
enum class RealTimeTaskStatus : std::uint8_t { Completed, DeadlineMissed, BudgetExceeded, DeadlineAndBudgetExceeded, Failed };
struct RealTimeTaskOptions {
 using Clock=std::chrono::steady_clock;
 Clock::time_point release_time{Clock::now()};
 std::chrono::nanoseconds relative_deadline{std::chrono::seconds(1)};
 std::chrono::nanoseconds execution_budget{std::chrono::milliseconds(100)};
};
struct RealTimeTaskResult {
 RealTimeTaskStatus status{RealTimeTaskStatus::Failed};
 std::chrono::nanoseconds queue_latency{0}, execution_time{0};
 RealTimeTaskOptions::Clock::time_point absolute_deadline{};
 std::exception_ptr exception{};
};
struct RealTimeSchedulerStats {
 std::uint64_t submitted{0},completed{0},deadline_misses{0},budget_overruns{0},failed{0},queued{0},active{0};
};
class RealTimeTaskScheduler {
 using Clock=RealTimeTaskOptions::Clock;
 struct Job { std::function<RealTimeTaskStatus()> execute; Clock::time_point release,deadline; std::chrono::nanoseconds budget; std::uint64_t sequence; };
 mutable std::mutex mutex_;
 std::mutex shutdown_mutex_;
 std::condition_variable cv_;
 std::vector<Job> jobs_;
 std::vector<std::thread> workers_;
 bool stopping_{false};
 std::uint64_t sequence_{0};
 std::atomic<std::uint64_t> submitted_{0},completed_{0},deadline_misses_{0},budget_overruns_{0},failed_{0},active_{0};
 static thread_local RealTimeTaskScheduler* current_scheduler_;
 void worker();
 void enqueue(Job job);
public:
 explicit RealTimeTaskScheduler(std::size_t worker_count=1);
 ~RealTimeTaskScheduler();
 RealTimeTaskScheduler(const RealTimeTaskScheduler&)=delete;
 RealTimeTaskScheduler& operator=(const RealTimeTaskScheduler&)=delete;
 template<class F>
 std::future<RealTimeTaskResult> submit(RealTimeTaskOptions options,F&& function) {
  static_assert(std::is_invocable_v<F&>,"Task callable must take no arguments");
  if(options.relative_deadline.count()<=0||options.execution_budget.count()<=0)
   throw std::invalid_argument("Real-time deadline and execution budget must be positive");
  if(options.relative_deadline>Clock::time_point::max()-options.release_time)
   throw std::invalid_argument("Real-time absolute deadline overflows steady_clock");
  auto promise=std::make_shared<std::promise<RealTimeTaskResult>>();
  auto future=promise->get_future();
  const auto release=options.release_time, deadline=release+options.relative_deadline;
  const auto budget=options.execution_budget;
  enqueue(Job{[promise,fn=std::forward<F>(function),release,deadline,budget]() mutable {
   RealTimeTaskResult result;result.absolute_deadline=deadline;
   const auto start=Clock::now();
   result.queue_latency=std::chrono::duration_cast<std::chrono::nanoseconds>(start-release);
   try { fn(); } catch(...) { result.exception=std::current_exception(); }
   const auto finish=Clock::now();
   result.execution_time=std::chrono::duration_cast<std::chrono::nanoseconds>(finish-start);
   const bool late=finish>deadline,over=result.execution_time>budget;
   if(result.exception)result.status=RealTimeTaskStatus::Failed;
   else if(late&&over)result.status=RealTimeTaskStatus::DeadlineAndBudgetExceeded;
   else if(late)result.status=RealTimeTaskStatus::DeadlineMissed;
   else if(over)result.status=RealTimeTaskStatus::BudgetExceeded;
   else result.status=RealTimeTaskStatus::Completed;
   const auto status=result.status;promise->set_value(std::move(result));return status;
  },release,deadline,budget,0});
  return future;
 }
 void shutdown();
 std::size_t worker_count()const noexcept{return workers_.size();}
 RealTimeSchedulerStats stats()const noexcept;
};
}
