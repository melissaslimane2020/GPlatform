#pragma once
#include "GPlatform/Events/EventBus.hpp"
#include "GPlatform/Events/AsyncEventQueue.hpp"
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>
namespace Engine {
enum class EventPriority : std::uint8_t { Critical=0, Normal=1, Background=2 };
struct DeadLetterEvent { std::uint64_t sequence{0}; std::size_t subscription_id{0}; std::string event_type; std::uint32_t attempts{0}; std::string error; };
struct AdvancedEventBusStats { std::uint64_t accepted{0},delivered{0},failed_attempts{0},retried{0},dead_lettered{0},dropped{0}; std::size_t queued{0},active{0},subscribers{0}; };
class AdvancedEventBus {
 struct Subscriber { std::size_t id; std::function<void(const void*)> callback; };
 struct Job { std::uint64_t sequence; std::size_t subscription_id; std::string event_type; EventPriority priority; std::uint32_t attempt,max_retries; std::function<void()> callback; };
 mutable std::mutex mutex_; std::condition_variable readable_,writable_;
 std::unordered_map<std::type_index,std::vector<Subscriber>> subscribers_;
 std::array<std::deque<Job>,3> queues_; std::vector<std::thread> workers_; std::vector<DeadLetterEvent> dead_letters_;
 EventBus synchronous_;
 std::size_t capacity_,queued_{0},active_{0},next_subscription_{1}; std::uint64_t next_sequence_{1};
 BackpressurePolicy policy_; bool started_{false},stopping_{false};
 std::atomic<std::uint64_t> accepted_{0},delivered_{0},failed_attempts_{0},retried_{0},dead_lettered_{0},dropped_{0};
 static std::size_t priority_index(EventPriority) noexcept;
 bool pop_oldest_locked(); void worker(); void record_dead_letter_locked(const Job&,const std::string&);
public:
 explicit AdvancedEventBus(std::size_t capacity=1024,BackpressurePolicy policy=BackpressurePolicy::Reject);
 ~AdvancedEventBus(); AdvancedEventBus(const AdvancedEventBus&)=delete; AdvancedEventBus& operator=(const AdvancedEventBus&)=delete;
 template<class E,class F> std::size_t subscribe(F&& callback) {
  std::lock_guard lock(mutex_);const auto id=next_subscription_++;
  subscribers_[std::type_index(typeid(E))].push_back({id,[fn=std::forward<F>(callback)](const void* value) mutable {fn(*static_cast<const E*>(value));}});return id;
 }
 template<class E> bool unsubscribe(std::size_t id) {
  std::lock_guard lock(mutex_);auto it=subscribers_.find(std::type_index(typeid(E)));if(it==subscribers_.end())return false;
  auto& list=it->second;const auto before=list.size();std::erase_if(list,[id](const Subscriber& item){return item.id==id;});
  const bool removed=before!=list.size();if(list.empty())subscribers_.erase(it);return removed;
 }
 template<class E,class F> std::size_t subscribe_sync(F&& callback){return synchronous_.subscribe<E>(std::forward<F>(callback));}
 template<class E> bool unsubscribe_sync(std::size_t id){return synchronous_.unsubscribe<E>(id);}
 template<class E> void publish_sync(const E& event)const{synchronous_.publish(event);}
 template<class E> bool post(const E& event,EventPriority priority=EventPriority::Normal,std::uint32_t max_retries=0,std::chrono::milliseconds timeout=std::chrono::milliseconds{100}) {
  auto payload=std::make_shared<E>(event);std::vector<std::pair<std::size_t,std::function<void(const void*)>>> targets;
  {std::lock_guard lock(mutex_);auto it=subscribers_.find(std::type_index(typeid(E)));if(it!=subscribers_.end())for(const auto& sub:it->second)targets.emplace_back(sub.id,sub.callback);}
  if(targets.empty()){accepted_.fetch_add(1,std::memory_order_relaxed);return true;}if(targets.size()>capacity_)return false;
  std::unique_lock lock(mutex_);if(!started_||stopping_)return false;
  const auto enough=[this,n=targets.size()]{return stopping_||capacity_-queued_>=n;};
  if(policy_==BackpressurePolicy::Block){if(!writable_.wait_for(lock,timeout,enough)||stopping_)return false;}
  else if(policy_==BackpressurePolicy::Reject){if(capacity_-queued_<targets.size())return false;}
  else while(capacity_-queued_<targets.size())if(!pop_oldest_locked())return false;
  const auto sequence=next_sequence_++;
  for(auto& target:targets){auto callback=target.second;Job job{sequence,target.first,typeid(E).name(),priority,0,max_retries,[payload,callback]{callback(payload.get());}};queues_[priority_index(priority)].push_back(std::move(job));++queued_;}
  accepted_.fetch_add(1,std::memory_order_relaxed);lock.unlock();readable_.notify_all();return true;
 }
 bool start(std::size_t worker_count=1);void stop();AdvancedEventBusStats stats()const;std::vector<DeadLetterEvent> dead_letters()const;
};
}
