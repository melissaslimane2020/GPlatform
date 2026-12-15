#include "Engine/Threading/ThreadPool.hpp"
#include <algorithm>
#include <iterator>
namespace Engine {
thread_local ThreadPool* ThreadPool::current_pool_=nullptr;
thread_local std::size_t ThreadPool::current_worker_=0;
ThreadPool::ThreadPool(std::size_t n) {
 if(!n) n=std::max(1u,std::thread::hardware_concurrency());
 local_queues_.reserve(n);
 victim_rng_.reserve(n);
 for(std::size_t i=0;i<n;++i) {
  local_queues_.push_back(std::make_unique<WorkerQueue>());
  victim_rng_.push_back(0x9e3779b97f4a7c15ULL ^ ((i+1)*0xbf58476d1ce4e5b9ULL));
 }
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
bool ThreadPool::take_best(std::deque<WorkItem>& q,WorkItem& out,bool prefer_newest) {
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
  const bool preferred_tie=prefer_newest ? it->sequence>best->sequence : it->sequence<best->sequence;
  if(candidate>best_score || (candidate==best_score && preferred_tie)){best=it;best_score=candidate;}
 }
 out=std::move(*best);q.erase(best);return true;
}
bool ThreadPool::take_local(std::size_t index,WorkItem& out) {
 auto& q=*local_queues_[index];std::lock_guard lock(q.mutex);
 // Owners consume the oldest task among equal effective priorities (FIFO).
 if(!take_best(q.items,out,false))return false;
 queued_.fetch_sub(1,std::memory_order_acq_rel);return true;
}
bool ThreadPool::take_global(WorkItem& out) {
 std::lock_guard lock(global_mutex_);
 if(!take_best(global_queue_,out,false))return false;
 queued_.fetch_sub(1,std::memory_order_acq_rel);return true;
}
bool ThreadPool::steal(std::size_t thief,WorkItem& out) {
 const auto count=local_queues_.size();
 if(count<2)return false;
 // Xorshift state is private to the owning worker; visit peers in a randomized
 // cyclic order so repeated idle workers do not all target worker zero first.
 auto& state=victim_rng_[thief];
 state^=state>>12;state^=state<<25;state^=state>>27;
 const auto start=static_cast<std::size_t>((state*0x2545F4914F6CDD1DULL)%(count-1));
 for(std::size_t offset=0;offset<count-1;++offset) {
  auto victim=(start+offset)%(count-1);
  if(victim>=thief)++victim;
  steal_attempts_.fetch_add(1,std::memory_order_relaxed);
  auto& q=*local_queues_[victim];std::lock_guard lock(q.mutex);
  // Thieves consume the oldest task among equal effective priorities (FIFO).
  if(take_best(q.items,out,false)){queued_.fetch_sub(1,std::memory_order_acq_rel);stolen_.fetch_add(1,std::memory_order_relaxed);return true;}
  failed_steals_.fetch_add(1,std::memory_order_relaxed);
 }
 return false;
}
bool ThreadPool::execute_one(std::size_t index) {
 WorkItem item;
 if(!(take_local(index,item)||take_global(item)||steal(index,item)))return false;
 active_.fetch_add(1,std::memory_order_relaxed);
 try{item.function();}catch(...){}
 active_.fetch_sub(1,std::memory_order_relaxed);
 completed_.fetch_add(1,std::memory_order_relaxed);
 return true;
}
void ThreadPool::worker(std::size_t index) {
 current_pool_=this;current_worker_=index;
 for(;;) {
  if(execute_one(index))continue;
  std::unique_lock lock(lifecycle_mutex_);
  cv_.wait(lock,[this]{return stopping_.load(std::memory_order_acquire)||queued_.load(std::memory_order_acquire)>0;});
  if(stopping_.load(std::memory_order_acquire)&&queued_.load(std::memory_order_acquire)==0)break;
 }
 current_pool_=nullptr;
}
void ThreadPool::shutdown() {
 // A worker may request shutdown, but it cannot join itself. Publish the stop
 // request and let a later non-worker caller perform the joins.
 if(current_pool_==this) {
  {std::lock_guard lifecycle(lifecycle_mutex_);stopping_.store(true,std::memory_order_release);}
  cv_.notify_all();
  return;
 }
 // Multiple external callers must not concurrently join the same std::thread.
 // Do not return merely because stopping_ is already set: an earlier worker
 // may have requested shutdown without joining any workers.
 std::lock_guard shutdown_guard(shutdown_mutex_);
 {std::lock_guard lifecycle(lifecycle_mutex_);stopping_.store(true,std::memory_order_release);}
 cv_.notify_all();
 for(auto& t:workers_)if(t.joinable())t.join();
}
ThreadPoolStats ThreadPool::stats()const noexcept {
 return {submitted_.load(std::memory_order_relaxed),completed_.load(std::memory_order_relaxed),stolen_.load(std::memory_order_relaxed),queued_.load(std::memory_order_relaxed),active_.load(std::memory_order_relaxed),steal_attempts_.load(std::memory_order_relaxed),failed_steals_.load(std::memory_order_relaxed)};
}
ThreadPool::~ThreadPool(){shutdown();}
}
