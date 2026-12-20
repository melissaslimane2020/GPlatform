#include <GPlatform/Events/DistributedOutboxRetryWorker.hpp>
#include <atomic>
#include <cassert>
#include <filesystem>
#include <limits>
#include <thread>
using namespace GPlatform::Events;
int main(){
 auto path=std::filesystem::temp_directory_path()/"gplatform-distributed-outbox-retry-test.journal";std::error_code ec;std::filesystem::remove(path,ec);
 OutboxEvent event;event.id={77};event.type="event";event.sequence=1;event.destinationPeer="peer";event.destinationTopic="topic";
 {
  EventOutbox outbox(path);assert(outbox.Append(event));EventRetryPolicy policy;policy.maxAttempts=4;policy.initialDelay=std::chrono::milliseconds(50);policy.maxDelay=std::chrono::milliseconds(100);policy.jitterRatio=0;
  std::atomic_int firstProcessCalls{0};
  {
   DistributedOutboxRetryWorker worker(outbox,[&](const OutboxEvent&,std::string&error){++firstProcessCalls;error="connection reset";return false;},policy,std::chrono::milliseconds(15),{},std::chrono::milliseconds(2));
   for(int i=0;i<100&&firstProcessCalls.load()==0;++i)std::this_thread::sleep_for(std::chrono::milliseconds(2));
   assert(firstProcessCalls.load()==1);worker.Stop();
  }
  const auto pending=outbox.Pending();assert(pending.size()==1&&pending[0].retryAttempts==1&&pending[0].lastError=="connection reset");
 }
 // Reopening the journal restores attempt count, last error, and the scheduled retry.
 {
  EventOutbox recovered(path);const auto pending=recovered.Pending();assert(pending.size()==1&&pending[0].retryAttempts==1);
  EventRetryPolicy policy;policy.maxAttempts=4;policy.initialDelay=std::chrono::milliseconds(5);policy.maxDelay=std::chrono::milliseconds(10);policy.jitterRatio=0;
  std::atomic_int resumedCalls{0};
  {
   DistributedOutboxRetryWorker worker(recovered,[&](const OutboxEvent&,std::string&){++resumedCalls;return true;},policy,std::chrono::milliseconds(15),{},std::chrono::milliseconds(2));
   for(int i=0;i<200&&resumedCalls.load()==0;++i)std::this_thread::sleep_for(std::chrono::milliseconds(2));
   assert(resumedCalls.load()==1);assert(worker.Snapshot().sent==1);worker.Stop();
  }
  const auto afterRetry=recovered.Pending();assert(afterRetry.size()==1&&afterRetry[0].retryAttempts==2);assert(recovered.Acknowledge(event.id));
 }
 {
  EventOutbox outbox(path);assert(outbox.Size()==0);OutboxEvent exhausted;exhausted.id={78};exhausted.type="event";exhausted.sequence=2;assert(outbox.Append(exhausted));
  const auto now=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
  assert(outbox.RecordAttempt(exhausted.id,now-200,now-100,now-100));assert(outbox.ScheduleRetry(exhausted.id,now-1,"ACK timeout"));
  EventRetryPolicy policy;policy.maxAttempts=1;policy.initialDelay=std::chrono::milliseconds(1);policy.maxDelay=std::chrono::milliseconds(1);policy.jitterRatio=0;std::atomic_int quarantined{0};
  {
   DistributedOutboxRetryWorker worker(outbox,[](const OutboxEvent&,std::string&){return true;},policy,std::chrono::milliseconds(10),[&](const OutboxEvent&item,std::string&){++quarantined;return item.id==EventId{78};},std::chrono::milliseconds(1));
   for(int i=0;i<100&&outbox.Size()!=0;++i)std::this_thread::sleep_for(std::chrono::milliseconds(2));worker.Stop();
  }
  assert(quarantined.load()==1&&outbox.Size()==0);
  OutboxEvent parked;parked.id={79};parked.type="event";parked.sequence=3;assert(outbox.Append(parked));
  const auto later=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
  assert(outbox.RecordAttempt(parked.id,later-200,later-100,later-100));assert(outbox.ScheduleRetry(parked.id,later-1,"retry budget exhausted"));
  std::atomic_int parkedCount{0};
  {
   DistributedOutboxRetryWorker worker(outbox,[](const OutboxEvent&,std::string&){return false;},policy,std::chrono::milliseconds(10),DistributedOutboxRetryWorker::Exhausted{},std::chrono::milliseconds(1));
   for(int i=0;i<100&&worker.Snapshot().exhausted==0;++i)std::this_thread::sleep_for(std::chrono::milliseconds(2));worker.Stop();
  }
  auto parkedState=outbox.Pending();assert(parkedState.size()==1&&parkedState[0].id==parked.id&&parkedState[0].nextAttemptAtUnixMs==std::numeric_limits<std::int64_t>::max());
  assert(outbox.ResetRetry(parked.id,later,"operator redrive"));auto reset=outbox.Pending().front();assert(reset.retryAttempts==0&&reset.nextAttemptAtUnixMs==later&&reset.lastError=="operator redrive");
 }
 {
  EventOutbox recovered(path);const auto pending=recovered.Pending();assert(pending.size()==1&&pending[0].id==EventId{79}&&pending[0].retryAttempts==0&&pending[0].lastError=="operator redrive");assert(recovered.Acknowledge(EventId{79}));
 }
 {
  EventOutbox outbox(path);OutboxEvent reentrant;reentrant.id={80};reentrant.type="event";reentrant.sequence=4;assert(outbox.Append(reentrant));
  EventRetryPolicy policy;policy.maxAttempts=2;policy.initialDelay=std::chrono::milliseconds(20);policy.maxDelay=std::chrono::milliseconds(20);policy.jitterRatio=0;
  std::shared_ptr<DistributedOutboxRetryWorker> worker;std::atomic_bool callbackMayStop{false};
  worker=std::make_shared<DistributedOutboxRetryWorker>(outbox,[&](const OutboxEvent&,std::string&error){while(!callbackMayStop.load())std::this_thread::yield();worker->Stop();error="stopped by sender";return false;},policy,std::chrono::milliseconds(10),{},std::chrono::milliseconds(1));
  callbackMayStop.store(true);
  for(int i=0;i<200&&worker->Snapshot().running;++i)std::this_thread::sleep_for(std::chrono::milliseconds(2));
  assert(worker->Snapshot().stopping&&!worker->Snapshot().running);worker.reset();assert(outbox.Size()==1);
 }
 std::filesystem::remove(path,ec);
}
