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
namespace Engine {
enum class TaskPriority : std::uint8_t { Background=0, Normal=1, High=2 };
struct ThreadPoolStats {
 std::uint64_t submitted{0}, completed{0}, stolen{0}, queued{0}, active{0};
 std::uint64_t steal_attempts{0}, failed_steals{0};
};
class ThreadPool {
 struct WorkItem {
  std::function<void()> function;
  TaskPriority priority{TaskPriority::Normal};
  std::uint64_t sequence{0};
  std::chrono::steady_clock::time_point enqueued;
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
 static thread_local ThreadPool* current_pool_;
 static thread_local std::size_t current_worker_;
 void worker(std::size_t index);
 bool take_local(std::size_t index,WorkItem& out);
 bool take_global(WorkItem& out);
 bool steal(std::size_t thief,WorkItem& out);
 bool take_best(std::deque<WorkItem>& queue,WorkItem& out,bool prefer_newest=false);
 void enqueue(std::function<void()> job,TaskPriority priority);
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
  using R=std::invoke_result_t<F,A...>;
  auto task=std::make_shared<std::packaged_task<R()>>(std::bind(std::forward<F>(f),std::forward<A>(a)...));
  auto result=task->get_future();
  enqueue([task]{(*task)();},priority);
  return result;
 }
 void shutdown();
 std::size_t worker_count()const noexcept{return workers_.size();}
 ThreadPoolStats stats()const noexcept;
};
}
