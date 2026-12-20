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
 :outbox_(o),sender_(std::move(s)),policy_(p),ackTimeout_(ack),pollInterval_(poll),exhausted_(std::move(exhausted)){
 if(!sender_||!policy_.Valid()||ackTimeout_.count()<=0||pollInterval_.count()<=0)throw std::invalid_argument("Invalid distributed Outbox retry worker configuration");
 metrics_.running=true;worker_=std::thread([this]{Run();});
}
DistributedOutboxRetryWorker::~DistributedOutboxRetryWorker(){Stop();}
void DistributedOutboxRetryWorker::Stop()noexcept{stopping_.store(true,std::memory_order_release);{std::scoped_lock lock(mutex_);metrics_.stopping=true;}changed_.notify_all();if(worker_.joinable()){if(worker_.get_id()==std::this_thread::get_id()){if(auto self=weak_from_this().lock()){try{std::thread([self]{self->Stop();}).detach();}catch(...){static std::mutex orphanMutex;static std::vector<std::shared_ptr<DistributedOutboxRetryWorker>> orphaned;{std::scoped_lock lock(orphanMutex);orphaned.push_back(std::move(self));}worker_.detach();}}return;}worker_.join();}std::scoped_lock lock(mutex_);metrics_.running=false;}
void DistributedOutboxRetryWorker::Wake()noexcept{changed_.notify_all();}
DistributedOutboxRetrySnapshot DistributedOutboxRetryWorker::Snapshot()const noexcept{std::scoped_lock lock(mutex_);return metrics_;}
void DistributedOutboxRetryWorker::Run()noexcept{
 while(!stopping_.load(std::memory_order_acquire)){
  const auto now=UnixMillis();(void)outbox_.Expire(now);auto pending=outbox_.Pending();std::sort(pending.begin(),pending.end(),[](const OutboxEvent&a,const OutboxEvent&b){return a.sequence==b.sequence?a.id.value<b.id.value:a.sequence<b.sequence;});
  for(const auto&item:pending){if(stopping_.load(std::memory_order_acquire))break;if(item.nextAttemptAtUnixMs>now)continue;
   if(item.retryAttempts>=policy_.maxAttempts){
    std::string reason=item.lastError.empty()?"distributed retry budget exhausted":item.lastError;bool quarantined=false;
    try{if(exhausted_)quarantined=exhausted_(item,reason);}catch(...){quarantined=false;}
    if(quarantined&&outbox_.Acknowledge(item.id)){std::scoped_lock lock(mutex_);++metrics_.exhausted;++metrics_.quarantined;continue;}
    if(!outbox_.ScheduleRetry(item.id,std::numeric_limits<std::int64_t>::max(),reason)){std::scoped_lock lock(mutex_);++metrics_.storageFailures;}
    {std::scoped_lock lock(mutex_);++metrics_.exhausted;}
    continue;
   }
   const auto attempt=item.retryAttempts+1;const auto delay=std::max<std::int64_t>(pollInterval_.count(),policy_.DelayForJittered(attempt,item.id.value).count());
   const auto maxTimestamp=std::numeric_limits<std::int64_t>::max();
   if(ackTimeout_.count()>maxTimestamp-now||delay>maxTimestamp-(now+ackTimeout_.count())){if(!outbox_.ScheduleRetry(item.id,maxTimestamp,"retry schedule exceeds timestamp range")){std::scoped_lock lock(mutex_);++metrics_.storageFailures;}continue;}
   const auto ackDeadline=now+ackTimeout_.count();const auto nextAttempt=ackDeadline+delay;
   if(!outbox_.RecordAttempt(item.id,now,ackDeadline,nextAttempt)){std::scoped_lock lock(mutex_);++metrics_.storageFailures;continue;}
   {std::scoped_lock lock(mutex_);++metrics_.attempts;}
   std::string error;bool sent=false;try{sent=sender_(item,error);}catch(const std::exception&e){error=e.what();}catch(...){error="Distributed sender threw an unknown exception";}
   if(sent){std::scoped_lock lock(mutex_);++metrics_.sent;}
   else{
    if(error.empty())error="Distributed transport rejected the event";
    const auto afterSend=UnixMillis();const auto retryAt=delay>maxTimestamp-afterSend?maxTimestamp:afterSend+delay;
    if(!outbox_.ScheduleRetry(item.id,retryAt,error)){std::scoped_lock lock(mutex_);++metrics_.storageFailures;}
    std::scoped_lock lock(mutex_);++metrics_.sendFailures;
   }
  }
  std::unique_lock lock(mutex_);changed_.wait_for(lock,pollInterval_,[&]{return stopping_.load(std::memory_order_acquire);});
 }
 std::scoped_lock lock(mutex_);metrics_.running=false;
}
}
