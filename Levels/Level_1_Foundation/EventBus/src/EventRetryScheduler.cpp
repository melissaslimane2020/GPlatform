#include "GPlatform/Events/EventRetryScheduler.hpp"
#include <condition_variable>
#include <limits>
#include <mutex>
#include <queue>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>
namespace GPlatform::Events {
struct EventRetryScheduler::State {
 struct Entry { RetryTaskId id=0; std::uint64_t order=0; std::chrono::steady_clock::time_point due; Task task; };
 struct Later { bool operator()(const std::shared_ptr<Entry>&a,const std::shared_ptr<Entry>&b)const noexcept { if(a->due!=b->due)return a->due>b->due;return a->order>b->order; } };
 mutable std::mutex mutex;std::mutex joinMutex;std::condition_variable changed;
 std::priority_queue<std::shared_ptr<Entry>,std::vector<std::shared_ptr<Entry>>,Later>queue;
 std::unordered_map<RetryTaskId,std::shared_ptr<Entry>>active;
 std::thread worker;std::thread::id workerId{};RetryTaskId nextId=1;
 std::uint64_t nextOrder=1,executed=0,failed=0;bool running=false,stopping=false,executePending=false;
};
void EventRetryScheduler::Worker(const std::shared_ptr<State>&s) {
 std::unique_lock lock(s->mutex);s->workerId=std::this_thread::get_id();
 for(;;) {
  while(!s->queue.empty()&&!s->active.contains(s->queue.top()->id))s->queue.pop();
  if(s->stopping&&(!s->executePending||s->queue.empty())){s->running=false;s->workerId={};s->changed.notify_all();return;}
  if(s->queue.empty()){s->changed.wait(lock,[&]{return s->stopping||!s->queue.empty();});continue;}
  const auto entry=s->queue.top();
  if(!s->stopping&&std::chrono::steady_clock::now()<entry->due){s->changed.wait_until(lock,entry->due);continue;}
  s->queue.pop();s->active.erase(entry->id);s->running=true;lock.unlock();
  bool failed=false;try{entry->task();}catch(...){failed=true;}
  lock.lock();s->running=false;if(failed)++s->failed;else ++s->executed;s->changed.notify_all();
 }
}
EventRetryScheduler::EventRetryScheduler():state_(std::make_shared<State>()){state_->worker=std::thread([s=state_]{Worker(s);});}
EventRetryScheduler::~EventRetryScheduler(){Shutdown(false);}
RetryTaskId EventRetryScheduler::Schedule(std::chrono::milliseconds delay,Task task) {
 if(!task||delay.count()<0)return 0;const auto s=state_;std::scoped_lock lock(s->mutex);
 if(s->stopping||s->nextId==0||s->nextId==std::numeric_limits<RetryTaskId>::max()||s->nextOrder==std::numeric_limits<std::uint64_t>::max())return 0;
 auto e=std::make_shared<State::Entry>();e->id=s->nextId++;e->order=s->nextOrder++;e->due=std::chrono::steady_clock::now()+delay;e->task=std::move(task);
 const auto id=e->id;s->active.emplace(id,e);s->queue.push(std::move(e));s->changed.notify_all();return id;
}
bool EventRetryScheduler::Cancel(RetryTaskId id)noexcept {if(!id)return false;const auto s=state_;std::scoped_lock lock(s->mutex);const bool removed=s->active.erase(id)!=0;if(removed)s->changed.notify_all();return removed;}
void EventRetryScheduler::Shutdown(bool executePending)noexcept {
 const auto s=state_;if(!s)return;bool calledFromWorker=false;
 {
  std::scoped_lock lock(s->mutex);
  if(!s->stopping){s->stopping=true;s->executePending=executePending;if(!executePending){s->active.clear();decltype(s->queue)empty;s->queue.swap(empty);}}
  calledFromWorker=s->workerId==std::this_thread::get_id()&&s->workerId!=std::thread::id{};
  s->changed.notify_all();
 }
 if(calledFromWorker){
  // Never block a worker behind an external joiner that is waiting for it.
  // If no join is active, detach is safe because the worker captures State.
  std::unique_lock joinLock(s->joinMutex,std::try_to_lock);
  if(joinLock.owns_lock()&&s->worker.joinable()&&s->worker.get_id()==std::this_thread::get_id())s->worker.detach();
  return;
 }
 std::lock_guard joinLock(s->joinMutex);
 if(s->worker.joinable())s->worker.join();
}
EventRetrySchedulerSnapshot EventRetryScheduler::Snapshot()const noexcept {const auto s=state_;std::scoped_lock lock(s->mutex);return{s->active.size(),s->executed,s->failed,s->running,s->stopping};}
} // namespace GPlatform::Events
