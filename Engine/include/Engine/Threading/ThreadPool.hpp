#pragma once
#include <condition_variable>
#include <functional>
#include <future>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <utility>
namespace Engine {
class ThreadPool {
 std::mutex mutex_;std::condition_variable cv_;std::queue<std::function<void()>> queue_;std::vector<std::thread> workers_;bool stopping_{false};void worker();
public:explicit ThreadPool(std::size_t count=0);~ThreadPool();ThreadPool(const ThreadPool&)=delete;ThreadPool& operator=(const ThreadPool&)=delete;
 template<class F,class... A>auto submit(F&& f,A&&... a)->std::future<std::invoke_result_t<F,A...>>{using R=std::invoke_result_t<F,A...>;auto task=std::make_shared<std::packaged_task<R()>>(std::bind(std::forward<F>(f),std::forward<A>(a)...));auto result=task->get_future();{std::lock_guard lock(mutex_);if(stopping_)throw std::runtime_error("ThreadPool stopped");queue_.emplace([task]{(*task)();});}cv_.notify_one();return result;}
 void shutdown();std::size_t worker_count()const noexcept{return workers_.size();}
};}
