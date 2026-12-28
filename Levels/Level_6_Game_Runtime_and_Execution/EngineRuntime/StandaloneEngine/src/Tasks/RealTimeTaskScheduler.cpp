#include "Engine/Tasks/RealTimeTaskScheduler.hpp"
#include <algorithm>
namespace Engine {
thread_local RealTimeTaskScheduler* RealTimeTaskScheduler::current_scheduler_=nullptr;
RealTimeTaskScheduler::RealTimeTaskScheduler(std::size_t count){if(count==0)count=1;workers_.reserve(count);try{for(std::size_t i=0;i<count;++i)workers_.emplace_back([this]{worker();});}catch(...){{std::lock_guard lock(mutex_);stopping_=true;}cv_.notify_all();for(auto&t:workers_)if(t.joinable())t.join();throw;}}
RealTimeTaskScheduler::~RealTimeTaskScheduler(){shutdown();}
void RealTimeTaskScheduler::enqueue(Job job){{std::lock_guard lock(mutex_);if(stopping_)throw std::runtime_error("RealTimeTaskScheduler is stopped");job.sequence=sequence_++;jobs_.push_back(std::move(job));submitted_.fetch_add(1,std::memory_order_relaxed);}cv_.notify_all();}
void RealTimeTaskScheduler::worker(){
 current_scheduler_=this;for(;;){Job selected;{
  std::unique_lock lock(mutex_);for(;;){if(stopping_&&jobs_.empty()){current_scheduler_=nullptr;return;}
   const auto now=Clock::now();auto best=jobs_.end();for(auto it=jobs_.begin();it!=jobs_.end();++it){if(!stopping_&&it->release>now)continue;if(best==jobs_.end()||it->deadline<best->deadline||(it->deadline==best->deadline&&it->sequence<best->sequence))best=it;}
   if(best!=jobs_.end()){selected=std::move(*best);jobs_.erase(best);break;}
   if(jobs_.empty())cv_.wait(lock,[this]{return stopping_||!jobs_.empty();});else{auto next=std::min_element(jobs_.begin(),jobs_.end(),[](const Job&a,const Job&b){return a.release<b.release;});cv_.wait_until(lock,next->release);}
  }}
  active_.fetch_add(1,std::memory_order_relaxed);RealTimeTaskStatus status=RealTimeTaskStatus::Failed;try{status=selected.execute();}catch(...){}
  if(status==RealTimeTaskStatus::DeadlineMissed||status==RealTimeTaskStatus::DeadlineAndBudgetExceeded)deadline_misses_.fetch_add(1,std::memory_order_relaxed);
  if(status==RealTimeTaskStatus::BudgetExceeded||status==RealTimeTaskStatus::DeadlineAndBudgetExceeded)budget_overruns_.fetch_add(1,std::memory_order_relaxed);
  if(status==RealTimeTaskStatus::Failed)failed_.fetch_add(1,std::memory_order_relaxed);active_.fetch_sub(1,std::memory_order_relaxed);completed_.fetch_add(1,std::memory_order_relaxed);
 }}
void RealTimeTaskScheduler::shutdown(){
 if(current_scheduler_==this){{std::lock_guard lock(mutex_);stopping_=true;}cv_.notify_all();return;}
 std::lock_guard shutdownGuard(shutdown_mutex_);{std::lock_guard lock(mutex_);stopping_=true;}cv_.notify_all();
 for(auto&t:workers_)if(t.joinable())t.join();workers_.clear();
}
RealTimeSchedulerStats RealTimeTaskScheduler::stats()const noexcept{std::lock_guard lock(mutex_);return{submitted_.load(std::memory_order_relaxed),completed_.load(std::memory_order_relaxed),deadline_misses_.load(std::memory_order_relaxed),budget_overruns_.load(std::memory_order_relaxed),failed_.load(std::memory_order_relaxed),static_cast<std::uint64_t>(jobs_.size()),active_.load(std::memory_order_relaxed)};}
}
