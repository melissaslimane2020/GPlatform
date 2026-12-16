#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <queue>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>
#include <stdexcept>
#include <string>
#include <optional>
namespace Engine {
class TaskCancelled final : public std::runtime_error {
public: TaskCancelled():std::runtime_error("Task was cancelled before execution"){}
};
class TaskDeadlineExceeded final : public std::runtime_error { public: TaskDeadlineExceeded():std::runtime_error("Task deadline expired before execution"){} };
class CancellationToken {
 std::shared_ptr<std::atomic_bool> state_;
 explicit CancellationToken(std::shared_ptr<std::atomic_bool> state):state_(std::move(state)){}
 friend class ThreadPool;
public:
 CancellationToken()=default;
 bool stop_requested()const noexcept{return state_&&state_->load(std::memory_order_acquire);}
 void cancel()const noexcept{if(state_)state_->store(true,std::memory_order_release);}
};
template<class R> struct TaskSubmission {
 std::future<R> future;
 CancellationToken cancellation;
 void cancel()const noexcept{cancellation.cancel();}
 bool cancellation_requested()const noexcept{return cancellation.stop_requested();}
};
enum class TaskPriority : std::uint8_t { Background=0, Normal=1, High=2 };
struct TaskOptions {
 using Clock=std::chrono::steady_clock;
 TaskPriority priority{TaskPriority::Normal};
 std::optional<Clock::time_point> deadline{};
 bool skip_if_deadline_missed{false};
 std::uint32_t max_retries{0};
};
struct ThreadPoolStats {
 std::uint64_t submitted{0}, completed{0}, stolen{0}, queued{0}, active{0};
 std::uint64_t steal_attempts{0}, failed_steals{0};
 std::uint64_t deadline_misses{0}, retries{0}, failed{0};
 std::uint64_t total_queue_wait_ns{0}, max_queue_wait_ns{0};
 std::uint64_t total_execution_ns{0}, max_execution_ns{0};
};
class ThreadPool {
 struct WorkItem {
  std::function<void()> function;
  TaskPriority priority{TaskPriority::Normal};
  std::uint64_t sequence{0};
  std::chrono::steady_clock::time_point enqueued;
  std::optional<TaskOptions::Clock::time_point> deadline;
  bool skip_if_deadline_missed{false};
 };
 struct WorkerQueue { std::mutex mutex; std::deque<WorkItem> items; };
 std::mutex lifecycle_mutex_, global_mutex_;
 // Serializes external joiners. Worker-initiated shutdown must not acquire it,
 // otherwise an external joiner could wait for that worker while it waits here.
 std::mutex shutdown_mutex_;
 std::condition_variable cv_;
 std::deque<WorkItem> global_queue_;
 std::vector<std::unique_ptr<WorkerQueue>> local_queues_;
 std::vector<std::thread> workers_;
 std::vector<std::uint64_t> victim_rng_;
 std::atomic_bool stopping_{false};
 std::atomic<std::uint64_t> queued_{0},active_{0},submitted_{0},completed_{0},stolen_{0},sequence_{0};
 std::atomic<std::uint64_t> steal_attempts_{0},failed_steals_{0};
 std::atomic<std::uint64_t> deadline_misses_{0},retries_{0},failed_{0};
 std::atomic<std::uint64_t> total_queue_wait_ns_{0},max_queue_wait_ns_{0},total_execution_ns_{0},max_execution_ns_{0};
 static thread_local ThreadPool* current_pool_;
 static thread_local std::size_t current_worker_;
 void worker(std::size_t index);
 bool execute_one(std::size_t index);
 bool take_local(std::size_t index,WorkItem& out);
 bool take_global(WorkItem& out);
 bool steal(std::size_t thief,WorkItem& out);
 bool take_best(std::deque<WorkItem>& queue,WorkItem& out,bool prefer_newest=false);
 void enqueue(std::function<void()> job,TaskPriority priority);
 void enqueue(std::function<void()> job,const TaskOptions& options);
public:
 explicit ThreadPool(std::size_t count=0);
 ~ThreadPool();
 ThreadPool(const ThreadPool&)=delete;
 ThreadPool& operator=(const ThreadPool&)=delete;
 template<class F,class... A>
 auto submit(F&& f,A&&... a)->std::future<std::invoke_result_t<F,A...>> {
  return submit(TaskPriority::Normal,std::forward<F>(f),std::forward<A>(a)...);
 }
 template<class F,class... A>
 auto submit(TaskPriority priority,F&& f,A&&... a)->std::future<std::invoke_result_t<F,A...>> {
  TaskOptions options;options.priority=priority;
  return submit_with_options(options,std::bind(std::forward<F>(f),std::forward<A>(a)...));
 }

 template<class F>
 auto submit_with_options(TaskOptions options,F&& function)->std::future<std::invoke_result_t<std::decay_t<F>&>> {
  using Fn=std::decay_t<F>;using R=std::invoke_result_t<Fn&>;
  if(options.skip_if_deadline_missed&&!options.deadline)throw std::invalid_argument("skip_if_deadline_missed requires a deadline");
  struct State { std::promise<R> promise; Fn fn; TaskOptions options; std::uint32_t attempts{0}; std::shared_ptr<std::function<void()>> job; };
  auto state=std::make_shared<State>(State{{},std::forward<F>(function),options,0,{}});
  auto future=state->promise.get_future();
  state->job=std::make_shared<std::function<void()>>();
  *state->job=[this,state]() mutable {
   if(state->options.skip_if_deadline_missed&&state->options.deadline&&TaskOptions::Clock::now()>*state->options.deadline) {
    try{state->promise.set_exception(std::make_exception_ptr(TaskDeadlineExceeded()));}catch(...){} state->job.reset();return;
   }
   try {
    if constexpr(std::is_void_v<R>){std::invoke(state->fn);state->promise.set_value();}
    else state->promise.set_value(std::invoke(state->fn));
    state->job.reset();
   } catch(...) {
    auto error=std::current_exception();
    if(state->attempts<state->options.max_retries&&!stopping_.load(std::memory_order_acquire)) {
     ++state->attempts;retries_.fetch_add(1,std::memory_order_relaxed);
     try{enqueue(*state->job,state->options);return;}catch(...){error=std::current_exception();}
    }
    failed_.fetch_add(1,std::memory_order_relaxed);
    try{state->promise.set_exception(error);}catch(...){} state->job.reset();
   }
  };
  enqueue(*state->job,state->options);
  return future;
 }

 template<class F>
 auto submit_cancellable(F&& function,TaskPriority priority=TaskPriority::Normal)
  ->TaskSubmission<std::invoke_result_t<F,CancellationToken>> {
  using R=std::invoke_result_t<F,CancellationToken>;
  auto state=std::make_shared<std::atomic_bool>(false);
  CancellationToken token(state);
  auto task=std::make_shared<std::packaged_task<R()>>(
   [fn=std::forward<F>(function),token]() mutable -> R {
    if(token.stop_requested())throw TaskCancelled();
    if constexpr(std::is_void_v<R>) { std::invoke(fn,token); return; }
    else return std::invoke(fn,token);
   });
  auto future=task->get_future();
  enqueue([task]{(*task)();},priority);
  return {std::move(future),std::move(token)};
 }
 template<class T>
 T wait_and_help(std::future<T>& future) {
  while(future.wait_for(std::chrono::milliseconds(0))!=std::future_status::ready) {
   if(current_pool_==this && execute_one(current_worker_))continue;
   future.wait_for(std::chrono::milliseconds(1));
  }
  if constexpr(std::is_void_v<T>) { future.get(); return; }
  else return future.get();
 }
 void shutdown();
 std::size_t worker_count()const noexcept{return workers_.size();}
 ThreadPoolStats stats()const noexcept;
};
}
