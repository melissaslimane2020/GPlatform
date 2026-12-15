#include "Engine/Threading/ThreadPool.hpp"
#include <algorithm>
namespace Engine {
ThreadPool::ThreadPool(std::size_t n){if(!n)n=std::max(1u,std::thread::hardware_concurrency());workers_.reserve(n);try{for(std::size_t i=0;i<n;++i)workers_.emplace_back([this]{worker();});}catch(...){ {std::lock_guard lock(mutex_);stopping_=true;}cv_.notify_all();for(auto& t:workers_)if(t.joinable())t.join();throw;}}
void ThreadPool::worker(){for(;;){std::function<void()> job;{std::unique_lock lock(mutex_);cv_.wait(lock,[this]{return stopping_||!queue_.empty();});if(stopping_&&queue_.empty())return;job=std::move(queue_.front());queue_.pop();}job();}}
void ThreadPool::shutdown(){{std::lock_guard lock(mutex_);if(stopping_)return;stopping_=true;}cv_.notify_all();for(auto& t:workers_)if(t.joinable())t.join();workers_.clear();}
ThreadPool::~ThreadPool(){shutdown();}
}
