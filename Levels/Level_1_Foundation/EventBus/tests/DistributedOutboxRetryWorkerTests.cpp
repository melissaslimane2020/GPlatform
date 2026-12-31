#include <GPlatform/Events/DistributedOutboxRetryWorker.hpp>
#include <GPlatform/Events/EventBus.hpp>
#include <atomic>
#include <cassert>
#include <filesystem>
#include <limits>
#include <thread>
#include <future>
using namespace GPlatform::Events;
int main(){
 auto path=std::filesystem::temp_directory_path()/"gplatform-distributed-outbox-retry-test.journal";std::error_code ec;std::filesystem::remove(path,ec);
 OutboxEvent event;event.id={77};event.type="event";event.sequence=1;event.destinationPeer="peer";event.destinationTopic="topic";
 {
  EventOutbox outbox(path);assert(outbox.Append(event));EventRetryPolicy policy;policy.maxAttempts=4;policy.initialDelay=std::chrono::milliseconds(50);policy.maxDelay=std::chrono::milliseconds(100);policy.jitterRatio=0;
  std::atomic_int firstProcessCalls{0};
  {
   DistributedOutboxRetryWorker worker(outbox,[&](const OutboxEvent&,std::string&error){++firstProcessCalls;error="connection reset";return false;},policy,std::chrono::milliseconds(15),DistributedOutboxRetryWorker::Exhausted{},std::chrono::milliseconds(2));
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
   DistributedOutboxRetryWorker worker(recovered,[&](const OutboxEvent&,std::string&){++resumedCalls;return true;},policy,std::chrono::milliseconds(15),DistributedOutboxRetryWorker::Exhausted{},std::chrono::milliseconds(2));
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
  worker=std::make_shared<DistributedOutboxRetryWorker>(outbox,[&](const OutboxEvent&,std::string&error){while(!callbackMayStop.load())std::this_thread::yield();worker->Stop();error="stopped by sender";return false;},policy,std::chrono::milliseconds(10),DistributedOutboxRetryWorker::Exhausted{},std::chrono::milliseconds(1));
  callbackMayStop.store(true);
  for(int i=0;i<200&&worker->Snapshot().running;++i)std::this_thread::sleep_for(std::chrono::milliseconds(2));
  assert(worker->Snapshot().stopping&&!worker->Snapshot().running);worker.reset();assert(outbox.Size()==1);
 }

 {
  EventOutbox outbox(path);OutboxEvent blocked;blocked.id={81};blocked.type="blocked.sender";blocked.sequence=5;assert(outbox.Append(blocked));
  EventRetryPolicy policy;policy.maxAttempts=2;policy.initialDelay=std::chrono::milliseconds(5);policy.maxDelay=std::chrono::milliseconds(5);policy.jitterRatio=0;
  std::promise<void>enteredPromise,releasePromise;auto entered=enteredPromise.get_future();auto release=releasePromise.get_future().share();
  DistributedOutboxRetryWorker worker(outbox,DistributedOutboxRetryWorker::LegacySender([&](const OutboxEvent&,std::string&error){enteredPromise.set_value();release.wait();error="released after stop request";return false;}),policy,std::chrono::seconds(5),DistributedOutboxRetryWorker::Exhausted{},std::chrono::milliseconds(1));
  assert(entered.wait_for(std::chrono::seconds(2))==std::future_status::ready);
  const auto started=std::chrono::steady_clock::now();assert(!worker.StopFor(std::chrono::milliseconds(25)));
  assert(std::chrono::steady_clock::now()-started<std::chrono::milliseconds(250));
  releasePromise.set_value();assert(worker.StopFor(std::chrono::seconds(2)));assert(!worker.Snapshot().running);
 }
 {
  EventOutbox outbox(path);OutboxEvent cancellable;cancellable.id={82};cancellable.type="cooperative.sender";cancellable.sequence=6;assert(outbox.Append(cancellable));
  EventRetryPolicy policy;policy.maxAttempts=2;policy.initialDelay=std::chrono::milliseconds(5);policy.maxDelay=std::chrono::milliseconds(5);policy.jitterRatio=0;
  std::promise<void>enteredPromise;auto entered=enteredPromise.get_future();
  DistributedOutboxRetryWorker worker(outbox,DistributedOutboxRetryWorker::Sender([&](const OutboxEvent&,std::string&error,std::stop_token stop,std::chrono::steady_clock::time_point deadline){enteredPromise.set_value();while(!stop.stop_requested()&&std::chrono::steady_clock::now()<deadline)std::this_thread::sleep_for(std::chrono::milliseconds(1));error="cooperative cancellation observed";return false;}),policy,std::chrono::seconds(5),DistributedOutboxRetryWorker::Exhausted{},std::chrono::milliseconds(1));
  assert(entered.wait_for(std::chrono::seconds(2))==std::future_status::ready);assert(worker.StopFor(std::chrono::seconds(1)));assert(!worker.Snapshot().running);
 }
 {
  EventOutbox outbox(path);OutboxEvent blocked;blocked.id={83};blocked.type="eventbus.shutdown.deadline";blocked.sequence=7;assert(outbox.Append(blocked));
  EventBus bus;EventRetryPolicy policy;policy.maxAttempts=2;policy.initialDelay=std::chrono::milliseconds(5);policy.maxDelay=std::chrono::milliseconds(5);policy.jitterRatio=0;
  std::promise<void>enteredPromise,releasePromise;auto entered=enteredPromise.get_future();auto release=releasePromise.get_future().share();
  auto retry=bus.StartDistributedOutboxRetry(outbox,DistributedOutboxRetryWorker::LegacySender([&](const OutboxEvent&,std::string&error){enteredPromise.set_value();release.wait();error="released after bounded bus shutdown";return false;}),policy,std::chrono::seconds(5),DistributedOutboxRetryWorker::Exhausted{},std::chrono::milliseconds(1));
  assert(retry&&entered.wait_for(std::chrono::seconds(2))==std::future_status::ready);
  const auto started=std::chrono::steady_clock::now();assert(bus.ShutdownForStatus(std::chrono::milliseconds(30))==EventShutdownStatus::TimedOut);
  assert(std::chrono::steady_clock::now()-started<std::chrono::milliseconds(300));
  releasePromise.set_value();assert(bus.ShutdownForStatus(std::chrono::seconds(2))==EventShutdownStatus::Stopped);assert(bus.Snapshot().state==EventBusState::Stopped);
 }

 {
  EventBus bus;assert(bus.ShutdownForStatus(std::chrono::milliseconds(-1))==EventShutdownStatus::InvalidTimeout);
  EventShutdownStatus callbackStatus=EventShutdownStatus::Stopped;
  auto subscription=bus.Subscribe<int>([&](const int&){callbackStatus=bus.ShutdownForStatus(std::chrono::seconds(1));});(void)subscription;
  assert(bus.Publish(1).status==EventStatus::Delivered);assert(callbackStatus==EventShutdownStatus::ReentrantCall);
  assert(bus.ShutdownForStatus(std::chrono::seconds(2))==EventShutdownStatus::Stopped);
 }

 {
  EventOutbox outbox(path);OutboxEvent expiring;expiring.id={84};expiring.type="deadline.sender";expiring.sequence=8;assert(outbox.Append(expiring));
  EventRetryPolicy policy;policy.maxAttempts=1;policy.initialDelay=std::chrono::milliseconds(5);policy.maxDelay=std::chrono::milliseconds(5);policy.jitterRatio=0;
  std::promise<void>cancelledPromise;auto cancelled=cancelledPromise.get_future();
  DistributedOutboxRetryWorker worker(outbox,DistributedOutboxRetryWorker::Sender([&](const OutboxEvent&,std::string&error,std::stop_token stop,std::chrono::steady_clock::time_point){while(!stop.stop_requested())std::this_thread::sleep_for(std::chrono::milliseconds(1));error="attempt deadline cancellation observed";cancelledPromise.set_value();return false;}),policy,std::chrono::milliseconds(60),DistributedOutboxRetryWorker::Exhausted{},std::chrono::milliseconds(1));
  assert(cancelled.wait_for(std::chrono::seconds(2))==std::future_status::ready);assert(worker.StopFor(std::chrono::seconds(1)));
 }

 // Shared ownership keeps the Outbox and callback dependencies alive until the worker exits.
 {
  auto ownedOutbox=std::make_shared<EventOutbox>(path);OutboxEvent owned;owned.id={85};owned.type="owned.dependencies";owned.sequence=9;assert(ownedOutbox->Append(owned));
  auto dependencyOwner=std::make_shared<int>(42);std::weak_ptr<EventOutbox> weakOutbox=ownedOutbox;std::weak_ptr<int> weakDependency=dependencyOwner;
  EventRetryPolicy ownedPolicy;ownedPolicy.maxAttempts=2;ownedPolicy.initialDelay=std::chrono::milliseconds(5);ownedPolicy.maxDelay=std::chrono::milliseconds(5);ownedPolicy.jitterRatio=0;
  std::promise<void> enteredPromise;auto entered=enteredPromise.get_future();
  auto ownedWorker=std::make_shared<DistributedOutboxRetryWorker>(ownedOutbox,dependencyOwner,DistributedOutboxRetryWorker::Sender([dependencyOwner,&enteredPromise](const OutboxEvent&,std::string&,std::stop_token stop,std::chrono::steady_clock::time_point){enteredPromise.set_value();while(!stop.stop_requested())std::this_thread::sleep_for(std::chrono::milliseconds(1));return false;}),ownedPolicy,std::chrono::seconds(5),DistributedOutboxRetryWorker::Exhausted{},std::chrono::milliseconds(1));
  assert(entered.wait_for(std::chrono::seconds(2))==std::future_status::ready);ownedOutbox.reset();dependencyOwner.reset();assert(!weakOutbox.expired()&&!weakDependency.expired());
  assert(ownedWorker->StopFor(std::chrono::seconds(1)));ownedWorker.reset();assert(weakOutbox.expired()&&weakDependency.expired());
 }
 // EventBus retains the worker and its complete dependency bundle through shutdown.
 {
  EventBus bus;auto ownedOutbox=std::make_shared<EventOutbox>(path);OutboxEvent owned;owned.id={86};owned.type="eventbus.owned";owned.sequence=10;assert(ownedOutbox->Append(owned));
  auto dependencies=std::make_shared<int>(7);std::weak_ptr<EventOutbox> weakOutbox=ownedOutbox;std::weak_ptr<int> weakDependencies=dependencies;
  EventRetryPolicy ownedPolicy;ownedPolicy.maxAttempts=2;ownedPolicy.initialDelay=std::chrono::milliseconds(5);ownedPolicy.maxDelay=std::chrono::milliseconds(5);ownedPolicy.jitterRatio=0;
  std::promise<void> enteredPromise;auto entered=enteredPromise.get_future();
  auto worker=bus.StartDistributedOutboxRetry(ownedOutbox,dependencies,DistributedOutboxRetryWorker::Sender([dependencies,&enteredPromise](const OutboxEvent&,std::string&,std::stop_token stop,std::chrono::steady_clock::time_point){enteredPromise.set_value();while(!stop.stop_requested())std::this_thread::sleep_for(std::chrono::milliseconds(1));return false;}),ownedPolicy,std::chrono::seconds(5),DistributedOutboxRetryWorker::Exhausted{},std::chrono::milliseconds(1));
  assert(worker&&entered.wait_for(std::chrono::seconds(2))==std::future_status::ready);ownedOutbox.reset();dependencies.reset();worker.reset();assert(!weakOutbox.expired()&&!weakDependencies.expired());
  assert(bus.ShutdownForStatus(std::chrono::seconds(1))==EventShutdownStatus::Stopped);assert(weakOutbox.expired()&&weakDependencies.expired());
 }

 // A successful transport send is not an acknowledgement. If the peer ACK is
 // lost, the durable Outbox must retry after the persisted ACK deadline.
 {
  const auto ackPath=std::filesystem::temp_directory_path()/"gplatform-distributed-outbox-lost-ack.journal";
  std::error_code ackEc;std::filesystem::remove(ackPath,ackEc);
  auto ackOutbox=std::make_shared<EventOutbox>(ackPath);
  OutboxEvent unacked;unacked.id={87};unacked.type="lost.ack";unacked.sequence=11;
  assert(ackOutbox->Append(unacked));
  EventRetryPolicy ackPolicy;ackPolicy.maxAttempts=3;ackPolicy.initialDelay=std::chrono::milliseconds(5);
  ackPolicy.maxDelay=std::chrono::milliseconds(5);ackPolicy.jitterRatio=0;
  auto senderLifetime=std::make_shared<int>(1);
  std::atomic_int sends{0};
  {
   DistributedOutboxRetryWorker worker(ackOutbox,senderLifetime,
    DistributedOutboxRetryWorker::Sender([&](const OutboxEvent&,std::string&error,std::stop_token,std::chrono::steady_clock::time_point){
     const auto call=++sends;
     if(call==1)return true; // Transport accepted; the peer ACK is deliberately lost.
     error="ACK deadline elapsed after first send";
     return false;
    }),ackPolicy,std::chrono::milliseconds(20),DistributedOutboxRetryWorker::Exhausted{},std::chrono::milliseconds(1));
   for(int i=0;i<500&&sends.load()<2;++i)std::this_thread::sleep_for(std::chrono::milliseconds(2));
   assert(sends.load()>=2);
   const auto snapshot=worker.Snapshot();
   assert(snapshot.attempts>=2&&snapshot.sent==1&&snapshot.sendFailures>=1);
   worker.Stop();
  }
  const auto durable=ackOutbox->Pending();
  assert(durable.size()==1&&durable.front().id==unacked.id);
  assert(durable.front().retryAttempts>=2);
  assert(durable.front().lastError=="ACK deadline elapsed after first send");
  assert(ackOutbox->Acknowledge(unacked.id));
  ackOutbox.reset();senderLifetime.reset();
  std::filesystem::remove(ackPath,ackEc);
 }
 std::filesystem::remove(path,ec);
}
