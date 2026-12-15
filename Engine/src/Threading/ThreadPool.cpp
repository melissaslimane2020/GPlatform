#include "Engine/Threading/ThreadPool.hpp"
#include <algorithm>
#include <iterator>
namespace Engine {
thread_local ThreadPool* ThreadPool::current_pool_=nullptr;
thread_local std::size_t ThreadPool::current_worker_=0;
ThreadPool::ThreadPool(std::size_t n) {
 if(!n) n=std::max(1u,std::thread::hardware_concurrency());
 local_queues_.reserve(n);
 for(std::size_t i=0;i<n;++i)local_queues_.push_back(std::make_unique<WorkerQueue>());
 workers_.reserve(n);
 try { for(std::size_t i=0;i<n;++i)workers_.emplace_back([this,i]{worker(i);}); }
 catch(...) { stopping_.store(true,std::memory_order_release);cv_.notify_all();for(auto& t:workers_)if(t.joinable())t.join();throw; }
}
void ThreadPool::enqueue(std::function<void()> job,TaskPriority priority) {
 std::lock_guard lifecycle(lifecycle_mutex_);
 if(stopping_.load(std::memory_order_acquire))throw std::runtime_error("ThreadPool stopped");
 WorkItem item{std::move(job),priority,sequence_.fetch_add(1,std::memory_order_relaxed),std::chrono::steady_clock::now()};
 if(current_pool_==this && current_worker_<local_queues_.size()) {
  auto& q=*local_queues_[current_worker_];std::lock_guard lock(q.mutex);q.items.push_back(std::move(item));queued_.fetch_add(1,std::memory_order_release);
 } else {
  std::lock_guard lock(global_mutex_);global_queue_.push_back(std::move(item));queued_.fetch_add(1,std::memory_order_release);
 }
 submitted_.fetch_add(1,std::memory_order_relaxed);cv_.notify_one();
}
bool ThreadPool::take_best(std::deque<WorkItem>& q,WorkItem& out) {
 if(q.empty())return false;
 const auto now=std::chrono::steady_clock::now();
 auto score=[&](const WorkItem& item) {
  const auto base=static_cast<int>(item.priority);
  const auto age=std::chrono::duration_cast<std::chrono::milliseconds>(now-item.enqueued).count()/250;
  return std::min(2,base+static_cast<int>(std::min<std::int64_t>(age,2)));
 };
 auto best=q.begin();int best_score=score(*best);
 for(auto it=std::next(q.begin());it!=q.end();++it) {
  const int candidate=score(*it);
  if(candidate>best_score || (candidate==best_score && it->sequence<best->sequence)){best=it;best_score=candidate;}
 }
 out=std::move(*best);q.erase(best);return true;
}
bool ThreadPool::take_local(std::size_t index,WorkItem& out) {
 auto& q=*local_queues_[index];std::lock_guard lock(q.mutex);
 if(!take_best(q.items,out))return false;
 queued_.fetch_sub(1,std::memory_order_acq_rel);return true;
}
bool ThreadPool::take_global(WorkItem& out) {
 std::lock_guard lock(global_mutex_);
 if(!take_best(global_queue_,out))return false;
 queued_.fetch_sub(1,std::memory_order_acq_rel);return true;
}
bool ThreadPool::steal(std::size_t thief,WorkItem& out) {
 const auto count=local_queues_.size();
 for(std::size_t offset=1;offset<count;++offset) {
  const auto victim=(thief+offset)%count;auto& q=*local_queues_[victim];std::lock_guard lock(q.mutex);
  if(take_best(q.items,out)){queued_.fetch_sub(1,std::memory_order_acq_rel);stolen_.fetch_add(1,std::memory_order_relaxed);return true;}
 }
 return false;
}
void ThreadPool::worker(std::size_t index) {
 current_pool_=this;current_worker_=index;
 for(;;) {
  WorkItem item;
  if(take_local(index,item)||take_global(item)||steal(index,item)) {
   active_.fetch_add(1,std::memory_order_relaxed);
   try{item.function();}catch(...){}
   active_.fetch_sub(1,std::memory_order_relaxed);completed_.fetch_add(1,std::memory_order_relaxed);continue;
  }
  std::unique_lock lock(lifecycle_mutex_);
  cv_.wait(lock,[this]{return stopping_.load(std::memory_order_acquire)||queued_.load(std::memory_order_acquire)>0;});
  if(stopping_.load(std::memory_order_acquire)&&queued_.load(std::memory_order_acquire)==0)break;
 }
 current_pool_=nullptr;
}
void ThreadPool::shutdown() {
 {std::lock_guard lock(lifecycle_mutex_);if(stopping_.exchange(true,std::memory_order_acq_rel))return;}
 cv_.notify_all();for(auto& t:workers_)if(t.joinable())t.join();workers_.clear();
}
ThreadPoolStats ThreadPool::stats()const noexcept {
 return {submitted_.load(std::memory_order_relaxed),completed_.load(std::memory_order_relaxed),stolen_.load(std::memory_order_relaxed),queued_.load(std::memory_order_relaxed),active_.load(std::memory_order_relaxed)};
}
ThreadPool::~ThreadPool(){shutdown();}
}
