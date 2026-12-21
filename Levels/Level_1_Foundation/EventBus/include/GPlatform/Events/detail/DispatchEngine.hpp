#pragma once
#include "../EventQueue.hpp"
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>
namespace GPlatform::Events::Detail {
struct DispatchEngine {
 template<class QueueConfiguration>
 DispatchEngine(QueueConfiguration&& queueConfiguration,std::size_t workerCount)
  :queue(std::forward<QueueConfiguration>(queueConfiguration)),configuredWorkers(workerCount){}
 template<class OnFailure,class OnExit>
 void RunWorker(OnFailure&& onFailure,OnExit&& onExit) {
  std::function<void()> task;
  while(queue.WaitPop(task)) {
   try { task(); } catch(...) { std::invoke(onFailure); }
  }
  workersExited.fetch_add(1,std::memory_order_acq_rel);
  std::invoke(onExit);
 }
 EventQueue queue;
 std::atomic<std::size_t> pendingTasks{0},activeDispatches{0};
 std::mutex drainMutex;
 std::condition_variable drained;
 std::vector<std::thread> workers;
 std::atomic<std::size_t> workersExited{0};
 std::size_t configuredWorkers=0;
};
}
