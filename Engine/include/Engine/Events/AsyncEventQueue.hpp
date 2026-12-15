#pragma once
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <queue>
#include <thread>
namespace Engine {
enum class BackpressurePolicy{Reject,Block,DropOldest};
class AsyncEventQueue{mutable std::mutex mutex_;std::condition_variable readable_,writable_;std::queue<std::function<void()>> queue_;std::thread worker_;std::size_t capacity_;BackpressurePolicy policy_;bool stopping_{},started_{};void run();
public:explicit AsyncEventQueue(std::size_t capacity=1024,BackpressurePolicy policy=BackpressurePolicy::Reject);~AsyncEventQueue();bool start();bool post(std::function<void()> event,std::chrono::milliseconds timeout=std::chrono::milliseconds{100});void stop();std::size_t pending()const;};
}
