#include "GPlatform/Events/EventQueue.hpp"
#include <algorithm>
#include <stdexcept>
#include <utility>
namespace GPlatform::Events {
EventQueue::EventQueue(EventQueuePolicy p):policy_(p){if(!p.capacity)throw std::invalid_argument("Queue capacity must be positive");if(p.overflow!=QueueOverflow::RejectNewest&&p.overflow!=QueueOverflow::DropOldest&&p.overflow!=QueueOverflow::BlockProducer)throw std::invalid_argument("Unknown queue overflow policy");}
bool EventQueue::Push(std::function<void()>t){return PushFor(std::move(t),std::chrono::milliseconds::max())==QueuePushStatus::Accepted;}
bool EventQueue::Push(std::function<void()>t,EventPriority p){return PushFor(std::move(t),std::chrono::milliseconds::max(),p)==QueuePushStatus::Accepted;}
QueuePushStatus EventQueue::PushFor(std::function<void()>t,std::chrono::milliseconds timeout,bool critical,std::size_t*dropped){return PushFor(std::move(t),timeout,critical?EventPriority::Critical:EventPriority::Normal,dropped);}
QueuePushStatus EventQueue::PushFor(std::function<void()>t,std::chrono::milliseconds timeout,EventPriority priority,std::size_t*dropped){
 if(dropped)*dropped=0;if(!t||timeout.count()<0||static_cast<unsigned>(priority)>4)return QueuePushStatus::Full;
 std::unique_lock lock(mutex_);if(closed_){++rejected_;return QueuePushStatus::Closed;}
 if(tasks_.size()>=policy_.capacity){switch(policy_.overflow){
 case QueueOverflow::RejectNewest:++rejected_;return QueuePushStatus::Full;
 case QueueOverflow::DropOldest:{auto i=tasks_.end();for(auto candidate=tasks_.begin();candidate!=tasks_.end();++candidate){if(candidate->priority==EventPriority::Critical)continue;if(i==tasks_.end()||candidate->priority>i->priority||(candidate->priority==i->priority&&candidate->enqueuedAt<i->enqueuedAt))i=candidate;}if(i==tasks_.end()){++rejected_;return QueuePushStatus::Full;}tasks_.erase(i);++dropped_;if(dropped)++*dropped;break;}
 case QueueOverflow::BlockProducer:{++blockedProducers_;auto pred=[&]{return closed_||tasks_.size()<policy_.capacity;};bool ready=timeout==std::chrono::milliseconds::max()?(space_.wait(lock,pred),true):space_.wait_for(lock,timeout,pred);if(!ready){++rejected_;return QueuePushStatus::TimedOut;}if(closed_){++rejected_;return QueuePushStatus::Closed;}break;}
 }}
 tasks_.push_back({std::move(t),priority,std::chrono::steady_clock::now()});++accepted_;highWatermark_=std::max(highWatermark_,tasks_.size());ready_.notify_one();return QueuePushStatus::Accepted;
}
bool EventQueue::WaitPop(std::function<void()>&t){
 std::unique_lock lock(mutex_);ready_.wait(lock,[&]{return closed_||!tasks_.empty();});if(tasks_.empty())return false;
 const auto now=std::chrono::steady_clock::now();auto best=tasks_.begin();auto score=[&](const Entry&e){const auto age=std::chrono::duration_cast<std::chrono::milliseconds>(now-e.enqueuedAt).count();const auto promotion=static_cast<unsigned>(std::max<std::int64_t>(0,age)/250);return promotion>=static_cast<unsigned>(e.priority)?0u:static_cast<unsigned>(e.priority)-promotion;};
 for(auto i=std::next(tasks_.begin());i!=tasks_.end();++i){const auto a=score(*i),b=score(*best);if(a<b||(a==b&&i->enqueuedAt<best->enqueuedAt))best=i;}
 t=std::move(best->task);enqueueToDispatch_.Observe(now-best->enqueuedAt);tasks_.erase(best);space_.notify_all();return true;
}
std::size_t EventQueue::Close(bool drain)noexcept{std::scoped_lock lock(mutex_);std::size_t removed=0;if(!closed_){closed_=true;if(!drain){auto n=tasks_.size();std::erase_if(tasks_,[](const Entry&e){return e.priority!=EventPriority::Critical;});removed=n-tasks_.size();dropped_+=removed;}}ready_.notify_all();space_.notify_all();return removed;}
std::size_t EventQueue::Size()const noexcept{std::scoped_lock lock(mutex_);return tasks_.size();}
EventQueueMetricsSnapshot EventQueue::Metrics()const noexcept{std::scoped_lock lock(mutex_);EventQueueMetricsSnapshot r;r.depth=tasks_.size();r.capacity=policy_.capacity;r.highWatermark=highWatermark_;r.criticalDepth=static_cast<std::size_t>(std::count_if(tasks_.begin(),tasks_.end(),[](const Entry&e){return e.priority==EventPriority::Critical;}));r.accepted=accepted_;r.rejected=rejected_;r.dropped=dropped_;r.blockedProducers=blockedProducers_;r.closed=closed_;r.enqueueToDispatch=enqueueToDispatch_.Snapshot();const auto now=std::chrono::steady_clock::now();for(const auto&e:tasks_){auto age=std::chrono::duration_cast<std::chrono::microseconds>(now-e.enqueuedAt).count();if(age>0)r.oldestEventAgeMicros=std::max(r.oldestEventAgeMicros,static_cast<std::uint64_t>(age));}return r;}
}
