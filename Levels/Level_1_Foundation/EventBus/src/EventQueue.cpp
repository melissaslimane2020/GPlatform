#include "GPlatform/Events/EventQueue.hpp"
#include <stdexcept>
#include <utility>
namespace GPlatform::Events {
EventQueue::EventQueue(EventQueuePolicy policy):policy_(policy) {
 if(!policy_.capacity) throw std::invalid_argument("Queue capacity must be positive");
 if(policy_.overflow!=QueueOverflow::RejectNewest && policy_.overflow!=QueueOverflow::DropOldest && policy_.overflow!=QueueOverflow::BlockProducer)
  throw std::invalid_argument("Unknown queue overflow policy");
}
bool EventQueue::Push(std::function<void()> task) {
 if(!task) return false;
 std::unique_lock lock(mutex_);
 if(closed_){++rejected_;return false;}
 if(tasks_.size()>=policy_.capacity) {
  switch(policy_.overflow) {
  case QueueOverflow::RejectNewest: ++rejected_; return false;
  case QueueOverflow::DropOldest: tasks_.pop_front(); ++dropped_; break;
  case QueueOverflow::BlockProducer:
   ++blockedProducers_;
   space_.wait(lock,[&]{return closed_||tasks_.size()<policy_.capacity;});
   if(closed_){++rejected_;return false;}
   break;
  }
 }
 tasks_.push_back(std::move(task)); ++accepted_;
 if(tasks_.size()>highWatermark_) highWatermark_=tasks_.size();
 ready_.notify_one(); return true;
}
bool EventQueue::WaitPop(std::function<void()>& task) {
 std::unique_lock lock(mutex_);
 ready_.wait(lock,[&]{return closed_||!tasks_.empty();});
 if(tasks_.empty()) return false;
 task=std::move(tasks_.front()); tasks_.pop_front(); space_.notify_one(); return true;
}
void EventQueue::Close(bool drain) noexcept {
 std::scoped_lock lock(mutex_);
 if(!closed_){closed_=true;if(!drain){dropped_+=tasks_.size();tasks_.clear();}}
 ready_.notify_all();space_.notify_all();
}
std::size_t EventQueue::Size() const noexcept {std::scoped_lock lock(mutex_);return tasks_.size();}
EventQueueMetricsSnapshot EventQueue::Metrics() const noexcept {
 std::scoped_lock lock(mutex_);
 return {tasks_.size(),policy_.capacity,highWatermark_,accepted_,rejected_,dropped_,blockedProducers_,closed_};
}
}
