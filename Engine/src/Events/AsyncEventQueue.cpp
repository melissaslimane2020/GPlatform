#include "Engine/Events/AsyncEventQueue.hpp"
#include <utility>
namespace Engine {
AsyncEventQueue::AsyncEventQueue(std::size_t c,BackpressurePolicy p):capacity_(c?c:1),policy_(p){}
AsyncEventQueue::~AsyncEventQueue(){stop();}
bool AsyncEventQueue::start(){std::lock_guard l(mutex_);if(started_)return false;stopping_=false;started_=true;worker_=std::thread([this]{run();});return true;}
bool AsyncEventQueue::post(std::function<void()> e,std::chrono::milliseconds timeout){if(!e)return false;std::unique_lock l(mutex_);if(!started_||stopping_)return false;if(queue_.size()>=capacity_){if(policy_==BackpressurePolicy::Reject)return false;if(policy_==BackpressurePolicy::DropOldest)queue_.pop();else if(!writable_.wait_for(l,timeout,[this]{return stopping_||queue_.size()<capacity_;}))return false;}if(stopping_)return false;queue_.push(std::move(e));readable_.notify_one();return true;}
void AsyncEventQueue::run(){for(;;){std::function<void()> e;{std::unique_lock l(mutex_);readable_.wait(l,[this]{return stopping_||!queue_.empty();});if(stopping_&&queue_.empty())return;e=std::move(queue_.front());queue_.pop();writable_.notify_one();}try{e();}catch(...){}}}
void AsyncEventQueue::stop(){{std::lock_guard l(mutex_);if(!started_)return;stopping_=true;}readable_.notify_all();writable_.notify_all();if(worker_.joinable())worker_.join();std::lock_guard l(mutex_);started_=false;while(!queue_.empty())queue_.pop();}
std::size_t AsyncEventQueue::pending()const{auto& m=const_cast<std::mutex&>(mutex_);std::lock_guard l(m);return queue_.size();}
}
