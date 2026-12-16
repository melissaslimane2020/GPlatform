#include "GPlatform/Events/EventQueue.hpp"
#include <stdexcept>
#include <utility>
namespace GPlatform::Events {
EventQueue::EventQueue(EventQueuePolicy p):policy_(p){if(!p.capacity)throw std::invalid_argument("Queue capacity must be positive");}
bool EventQueue::Push(std::function<void()>f){if(!f)return false;std::unique_lock l(mutex_);if(policy_.overflow==QueueOverflow::BlockProducer)space_.wait(l,[&]{return closed_||tasks_.size()<policy_.capacity;});if(closed_||tasks_.size()>=policy_.capacity)return false;tasks_.push_back(std::move(f));ready_.notify_one();return true;}
bool EventQueue::WaitPop(std::function<void()>&f){std::unique_lock l(mutex_);ready_.wait(l,[&]{return closed_||!tasks_.empty();});if(tasks_.empty())return false;f=std::move(tasks_.front());tasks_.pop_front();space_.notify_one();return true;}
void EventQueue::Close(bool drain)noexcept{std::scoped_lock l(mutex_);closed_=true;if(!drain)tasks_.clear();ready_.notify_all();space_.notify_all();}
std::size_t EventQueue::Size()const noexcept{std::scoped_lock l(mutex_);return tasks_.size();}
}
