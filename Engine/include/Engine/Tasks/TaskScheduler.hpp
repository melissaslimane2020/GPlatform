#pragma once
#include "Engine/Threading/ThreadPool.hpp"
#include <atomic>
#include <memory>
#include <utility>
namespace Engine {
class CancellationToken{std::shared_ptr<std::atomic_bool> flag_;explicit CancellationToken(std::shared_ptr<std::atomic_bool> f):flag_(std::move(f)){}friend class TaskScheduler;public:bool cancelled()const noexcept{return flag_&&flag_->load(std::memory_order_acquire);}};
class TaskScheduler{ThreadPool pool_;public:explicit TaskScheduler(std::size_t workers=0):pool_(workers){}template<class F>auto schedule(F&& f){auto flag=std::make_shared<std::atomic_bool>(false);CancellationToken token(flag);auto future=pool_.submit([fn=std::forward<F>(f),token]()mutable{if(!token.cancelled())fn(token);});return std::pair{std::move(future),[flag]{flag->store(true,std::memory_order_release);}};}void shutdown(){pool_.shutdown();}std::size_t worker_count()const noexcept{return pool_.worker_count();}};
}
