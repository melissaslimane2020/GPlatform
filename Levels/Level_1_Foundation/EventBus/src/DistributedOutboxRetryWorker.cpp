#include "GPlatform/Events/DistributedOutboxRetryWorker.hpp"
#include <algorithm>
#include <exception>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>
namespace GPlatform::Events {
std::int64_t DistributedOutboxRetryWorker::UnixMillis()noexcept{return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();}
DistributedOutboxRetryWorker::DistributedOutboxRetryWorker(EventOutbox&o,Sender s,EventRetryPolicy p,std::chrono::milliseconds ack,Exhausted exhausted,std::chrono::milliseconds poll)
 :outbox_(std::shared_ptr<EventOutbox>(&o,[](EventOutbox*){})),sender_(std::move(s)),policy_(p),ackTimeout_(ack),pollInterval_(poll),exhausted_(std::move(exhausted)){
 if(!sender_||!policy_.Valid()||ackTimeout_.count()<=0||pollInterval_.count()<=0)throw std::invalid_argument("Invalid distributed Outbox retry worker configuration");
 metrics_.running=true;worker_=std::thread([this]{Run();});
}
DistributedOutboxRetryWorker::DistributedOutboxRetryWorker(std::shared_ptr<EventOutbox> outbox,std::shared_ptr<void> lifetime,Sender sender,EventRetryPolicy policy,std::chrono::milliseconds ack,Exhausted exhausted,std::chrono::milliseconds poll)
 :outbox_(std::move(outbox)),senderLifetime_(std::move(lifetime)),sender_(std::move(sender)),policy_(policy),ackTimeout_(ack),pollInterval_(poll),exhausted_(std::move(exhausted)){
 if(!outbox_||!senderLifetime_||!sender_||!policy_.Valid()||ackTimeout_.count()<=0||pollInterval_.count()<=0)throw std::invalid_argument("Shared retry worker requires owned Outbox, sender dependencies, and valid timing policy");
 metrics_.running=true;worker_=std::thread([this]{Run();});
}
DistributedOutboxRetryWorker::Sender DistributedOutboxRetryWorker::AdaptLegacySender(LegacySender sender){
 if(!sender)throw std::invalid_argument("Distributed Outbox retry worker requires a Sender");
 return [legacy=std::move(sender)](const OutboxEvent&e,std::string&error,std::stop_token stop,std::chrono::steady_clock::time_point deadline){
  if(stop.stop_requested()||std::chrono::steady_clock::now()>=deadline){error="Retry send cancelled before legacy Sender invocation";return false;}
  return legacy(e,error);
 };
}
DistributedOutboxRetryWorker::DistributedOutboxRetryWorker(std::shared_ptr<EventOutbox> outbox,std::shared_ptr<void> lifetime,LegacySender sender,EventRetryPolicy policy,std::chrono::milliseconds ack,Exhausted exhausted,std::chrono::milliseconds poll)
 :DistributedOutboxRetryWorker(std::move(outbox),std::move(lifetime),AdaptLegacySender(std::move(sender)),policy,ack,std::move(exhausted),poll){}
DistributedOutboxRetryWorker::DistributedOutboxRetryWorker(EventOutbox&o,LegacySender s,EventRetryPolicy p,std::chrono::milliseconds ack,Exhausted exhausted,std::chrono::milliseconds poll)
 :DistributedOutboxRetryWorker(o,AdaptLegacySender(std::move(s)),p,ack,std::move(exhausted),poll){}
DistributedOutboxRetryWorker::~DistributedOutboxRetryWorker(){Stop();}
void DistributedOutboxRetryWorker::RequestStop()noexcept{stopSource_.request_stop();{std::scoped_lock lock(mutex_);metrics_.stopping=true;}changed_.notify_all();}
bool DistributedOutboxRetryWorker::StopFor(std::chrono::milliseconds timeout)noexcept{
 if(timeout.count()<0)return false;
 const auto started=std::chrono::steady_clock::now();
 const auto maxTimeout=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::time_point::max()-started);
 const auto deadline=timeout==std::chrono::milliseconds::max()||timeout>=maxTimeout?std::chrono::steady_clock::time_point::max():started+timeout;
 RequestStop();
 {
  std::scoped_lock lock(mutex_);
  if(workerId_==std::this_thread::get_id()&&workerId_!=std::thread::id{})return false;
 }
 std::unique_lock<std::timed_mutex> joinLock(joinMutex_,std::defer_lock);
 if(deadline==std::chrono::steady_clock::time_point::max())joinLock.lock();
 else if(!joinLock.try_lock_until(deadline))return false;
 if(!worker_.joinable())return true;
 std::unique_lock lock(mutex_);const auto done=[&]{return !metrics_.running;};bool ready=false;
 if(deadline==std::chrono::steady_clock::time_point::max()){changed_.wait(lock,done);ready=true;}
 else ready=changed_.wait_until(lock,deadline,done);
 lock.unlock();if(!ready)return false;worker_.join();return true;
}
void DistributedOutboxRetryWorker::Stop()noexcept{(void)StopFor(std::chrono::milliseconds::max());}
void DistributedOutboxRetryWorker::Wake()noexcept{changed_.notify_all();}
DistributedOutboxRetrySnapshot DistributedOutboxRetryWorker::Snapshot()const noexcept{std::scoped_lock lock(mutex_);auto r=metrics_;r.retryLatency=retryLatency_.Snapshot();r.storageLatency=storageLatency_.Snapshot();return r;}
void DistributedOutboxRetryWorker::Run()noexcept{
 {std::scoped_lock lock(mutex_);workerId_=std::this_thread::get_id();}
 const auto stop=stopSource_.get_token();
 while(!stop.stop_requested()){
  const auto now=UnixMillis();(void)outbox_->Expire(now);auto pending=outbox_->Pending();std::sort(pending.begin(),pending.end(),[](const OutboxEvent&a,const OutboxEvent&b){return a.sequence==b.sequence?a.id.value<b.id.value:a.sequence<b.sequence;});
  for(const auto&item:pending){if(stop.stop_requested())break;if(item.nextAttemptAtUnixMs>now)continue;
   if(item.retryAttempts>=policy_.maxAttempts){
    std::string reason=item.lastError.empty()?"distributed retry budget exhausted":item.lastError;bool quarantined=false;
    try{if(exhausted_)quarantined=exhausted_(item,reason);}catch(...){quarantined=false;}
    if(quarantined&&outbox_->Acknowledge(item.id)){std::scoped_lock lock(mutex_);++metrics_.exhausted;++metrics_.quarantined;continue;}
    if(!outbox_->ScheduleRetry(item.id,std::numeric_limits<std::int64_t>::max(),reason)){std::scoped_lock lock(mutex_);++metrics_.storageFailures;}
    {std::scoped_lock lock(mutex_);++metrics_.exhausted;}
    continue;
   }
   const auto attempt=item.retryAttempts+1;const auto delay=std::max<std::int64_t>(pollInterval_.count(),policy_.DelayForJittered(attempt,item.id.value).count());
   const auto maxTimestamp=std::numeric_limits<std::int64_t>::max();
   if(ackTimeout_.count()>maxTimestamp-now||delay>maxTimestamp-(now+ackTimeout_.count())){if(!outbox_->ScheduleRetry(item.id,maxTimestamp,"retry schedule exceeds timestamp range")){std::scoped_lock lock(mutex_);++metrics_.storageFailures;}continue;}
   const auto ackDeadline=now+ackTimeout_.count();const auto nextAttempt=ackDeadline+delay;
   const auto storageStarted=std::chrono::steady_clock::now();const bool recorded=outbox_->RecordAttempt(item.id,now,ackDeadline,nextAttempt);storageLatency_.Observe(std::chrono::steady_clock::now()-storageStarted);if(!recorded){std::scoped_lock lock(mutex_);++metrics_.storageFailures;metrics_.storageHealthy=false;continue;}{std::scoped_lock lock(mutex_);metrics_.storageHealthy=true;}
   {std::scoped_lock lock(mutex_);++metrics_.attempts;}
   const auto sendStarted=std::chrono::steady_clock::now();
   const auto maxSteadyTimeout=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::time_point::max()-sendStarted);
   const auto sendDeadline=ackTimeout_>=maxSteadyTimeout?std::chrono::steady_clock::time_point::max():sendStarted+std::chrono::duration_cast<std::chrono::steady_clock::duration>(ackTimeout_);
   std::stop_source attemptCancellation;
   std::stop_callback busCancellation(stop,[&attemptCancellation]{attemptCancellation.request_stop();});
   std::mutex deadlineMutex;std::condition_variable_any deadlineChanged;
   std::jthread deadlineWatcher([&](std::stop_token watcherStop){
    std::unique_lock lock(deadlineMutex);
    const bool interrupted=deadlineChanged.wait_until(lock,watcherStop,sendDeadline,[]{return false;});
    if(!interrupted&&!watcherStop.stop_requested())attemptCancellation.request_stop();
   });
   std::string error;bool sent=false;
   try{if(!attemptCancellation.stop_requested())sent=sender_(item,error,attemptCancellation.get_token(),sendDeadline);}catch(const std::exception&e){error=e.what();}catch(...){error="Distributed sender threw an unknown exception";}
   deadlineWatcher.request_stop();deadlineChanged.notify_all();retryLatency_.Observe(std::chrono::steady_clock::now()-sendStarted);
   if(stop.stop_requested())break;
   if(std::chrono::steady_clock::now()>=sendDeadline){sent=false;if(error.empty())error="Distributed sender exceeded its deadline";}
   if(sent){std::scoped_lock lock(mutex_);++metrics_.sent;metrics_.transportHealthy=true;}
   else{
    if(error.empty())error="Distributed transport rejected the event";
    const auto afterSend=UnixMillis();const auto retryAt=delay>maxTimestamp-afterSend?maxTimestamp:afterSend+delay;
    const auto retryStorageStarted=std::chrono::steady_clock::now();const bool scheduled=outbox_->ScheduleRetry(item.id,retryAt,error);storageLatency_.Observe(std::chrono::steady_clock::now()-retryStorageStarted);if(!scheduled){std::scoped_lock lock(mutex_);++metrics_.storageFailures;metrics_.storageHealthy=false;}else{std::scoped_lock lock(mutex_);metrics_.storageHealthy=true;}
    std::scoped_lock lock(mutex_);++metrics_.sendFailures;metrics_.transportHealthy=false;
   }
  }
  std::unique_lock lock(mutex_);changed_.wait_for(lock,pollInterval_,[&]{return stop.stop_requested();});
 }
 {std::scoped_lock lock(mutex_);metrics_.running=false;workerId_={};}changed_.notify_all();
}
}
