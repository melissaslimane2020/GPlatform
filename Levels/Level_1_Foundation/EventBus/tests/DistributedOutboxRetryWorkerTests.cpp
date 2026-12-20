#include <GPlatform/Events/DistributedOutboxRetryWorker.hpp>
#include <atomic>
#include <cassert>
#include <filesystem>
#include <thread>
using namespace GPlatform::Events;
int main(){
 auto path=std::filesystem::temp_directory_path()/"gplatform-distributed-outbox-retry-test.journal";std::error_code ec;std::filesystem::remove(path,ec);
 OutboxEvent event;event.id={77};event.type="event";event.sequence=1;event.destinationPeer="peer";event.destinationTopic="topic";
 {
  EventOutbox outbox(path);assert(outbox.Append(event));EventRetryPolicy policy;policy.maxAttempts=4;policy.initialDelay=std::chrono::milliseconds(5);policy.maxDelay=std::chrono::milliseconds(10);policy.jitterRatio=0;
  std::atomic_int calls{0};
  {
   DistributedOutboxRetryWorker worker(outbox,[&](const OutboxEvent&,std::string&error){const int n=++calls;if(n==1){error="connection reset";return false;}return true;},policy,std::chrono::milliseconds(15),{},std::chrono::milliseconds(2));
   for(int i=0;i<200&&calls.load()<2;++i)std::this_thread::sleep_for(std::chrono::milliseconds(2));
   assert(calls.load()>=2);const auto metrics=worker.Snapshot();assert(metrics.attempts>=2&&metrics.sent>=1&&metrics.sendFailures>=1);worker.Stop();
  }
  const auto pending=outbox.Pending();assert(pending.size()==1&&pending[0].retryAttempts>=2);assert(outbox.Acknowledge(event.id));
 }
 {
  EventOutbox outbox(path);assert(outbox.Size()==0);OutboxEvent exhausted;exhausted.id={78};exhausted.type="event";exhausted.sequence=2;assert(outbox.Append(exhausted));
  const auto now=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
  assert(outbox.RecordAttempt(exhausted.id,now-200,now-100,now-100));assert(outbox.ScheduleRetry(exhausted.id,now-1,"ACK timeout"));
 }
 {
  EventOutbox outbox(path);EventRetryPolicy policy;policy.maxAttempts=1;policy.initialDelay=std::chrono::milliseconds(1);policy.maxDelay=std::chrono::milliseconds(1);policy.jitterRatio=0;std::atomic_int quarantined{0};
  {
   DistributedOutboxRetryWorker worker(outbox,[](const OutboxEvent&,std::string&){return true;},policy,std::chrono::milliseconds(10),[&](const OutboxEvent&item,std::string&){++quarantined;return item.id==EventId{78};},std::chrono::milliseconds(1));
   for(int i=0;i<100&&outbox.Size()!=0;++i)std::this_thread::sleep_for(std::chrono::milliseconds(2));worker.Stop();
  }
  assert(quarantined.load()==1&&outbox.Size()==0);
 }
 std::filesystem::remove(path,ec);
}
