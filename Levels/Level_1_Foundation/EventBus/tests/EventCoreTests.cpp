#include <GPlatform/Events/Events.hpp>
#include <atomic>
#include <cassert>
#include <chrono>
#include <future>
#include <thread>
#include <vector>
using namespace GPlatform::Events;
struct Ping{int value=0;};
struct Checked{int value=0;};
struct AsyncFailure{};
struct AsyncConsumerEvent{};struct AsyncOtherConsumerEvent{};struct LimitedAsyncEvent{};struct QueuedAsyncEvent{};struct AsyncSnapshotBlockerEvent{};struct AsyncSnapshotTargetEvent{};
template<>struct GPlatform::Events::EventSchema<Checked>{static constexpr std::uint32_t Version=1;static EventSchemaDescriptor Descriptor(){return{"tests.checked","EventBusTests",Version};}static bool Validate(const Checked&v,std::string&e){if(v.value<0){e="negative";return false;}return true;}};
int main(){
 EventBus bus(EventBusConfig{EventQueuePolicy{32,QueueOverflow::RejectNewest},2,true});bus.Router().SetAllowUnregisteredLocal(true);
 std::atomic<int> sum{0};
 auto sub=bus.Subscribe<Ping>([&](const Ping&p){sum+=p.value;});
 assert(bus.Publish(Ping{2}).delivered==1);assert(sum==2);
 auto once=bus.Subscribe<Ping>([&](const Ping&){sum+=10;},{EventPriority::High,true});
 bus.Publish(Ping{1});bus.Publish(Ping{1});assert(sum==14);
 assert(!bus.Schemas().Register<Ping>()); // no compiler-specific typeid name is accepted as a wire identity
 assert(bus.Schemas().Register<Checked>());
 assert(bus.Publish(Checked{-1}).status==EventStatus::ValidationFailed);
 std::promise<void> delivered;auto future=delivered.get_future();
 std::promise<EventStatus> asyncCompletion;auto completionFuture=asyncCompletion.get_future();
 auto asyncSub=bus.Subscribe<Ping>([&](const Ping&){delivered.set_value();});
 assert(bus.PublishAsync(Ping{1},{},[&](const EventResult&r){asyncCompletion.set_value(r.status);}).status==EventStatus::AcceptedQueued);assert(future.wait_for(std::chrono::seconds(2))==std::future_status::ready);assert(completionFuture.wait_for(std::chrono::seconds(2))==std::future_status::ready);assert(completionFuture.get()==EventStatus::Delivered);
 auto asyncFailure=bus.Subscribe<AsyncFailure>([](const AsyncFailure&){throw std::runtime_error("async failure");});
 std::promise<EventStatus> failureCompletion;auto failureFuture=failureCompletion.get_future();
 assert(bus.PublishAsync(AsyncFailure{},{},[&](const EventResult&r){failureCompletion.set_value(r.status);}).status==EventStatus::AcceptedQueued);
 assert(failureFuture.wait_for(std::chrono::seconds(2))==std::future_status::ready);assert(failureFuture.get()==EventStatus::ListenerFailed);

 {
  std::atomic<bool>entered{false},release{false};std::promise<EventResult>firstDone,overloadDone,otherDone;auto firstFuture=firstDone.get_future();auto overloadFuture=overloadDone.get_future();auto otherFuture=otherDone.get_future();
  EventSubscriptionOptions shared;shared.consumerId="async-shared-consumer";shared.maxPendingDeliveries=1;
  auto blocking=bus.Subscribe<AsyncConsumerEvent>([&](const AsyncConsumerEvent&){entered.store(true,std::memory_order_release);while(!release.load(std::memory_order_acquire))std::this_thread::yield();},shared);std::atomic<int>fanoutCalls{0};EventSubscriptionOptions fanoutOptions;fanoutOptions.consumerId="async-independent-fanout";auto fanout=bus.Subscribe<AsyncConsumerEvent>([&](const AsyncConsumerEvent&){++fanoutCalls;},fanoutOptions);
  EventSubscriptionOptions otherOptions;otherOptions.consumerId="independent-consumer";std::atomic<int>otherCalls{0};
  auto independent=bus.Subscribe<AsyncOtherConsumerEvent>([&](const AsyncOtherConsumerEvent&){++otherCalls;},otherOptions);
  assert(bus.PublishAsync(AsyncConsumerEvent{},{},[&](const EventResult&r){firstDone.set_value(r);}).status==EventStatus::AcceptedQueued);
  while(!entered.load(std::memory_order_acquire))std::this_thread::yield();
  assert(bus.PublishAsync(AsyncConsumerEvent{},{},[&](const EventResult&r){overloadDone.set_value(r);}).status==EventStatus::AcceptedQueued);
  assert(bus.PublishAsync(AsyncOtherConsumerEvent{},{},[&](const EventResult&r){otherDone.set_value(r);}).status==EventStatus::AcceptedQueued);
  assert(overloadFuture.wait_for(std::chrono::seconds(2))==std::future_status::ready);
  auto overloadedResult=overloadFuture.get();assert(overloadedResult.status==EventStatus::ConsumerOverloaded&&overloadedResult.delivered==1&&fanoutCalls==1);
  assert(otherFuture.wait_for(std::chrono::seconds(2))==std::future_status::ready);
  assert(otherFuture.get().status==EventStatus::Delivered&&otherCalls==1);
  release.store(true,std::memory_order_release);assert(firstFuture.wait_for(std::chrono::seconds(2))==std::future_status::ready);
  auto firstResult=firstFuture.get();assert(firstResult.status==EventStatus::Delivered&&firstResult.delivered==2&&fanoutCalls==2);
  (void)blocking;(void)fanout;(void)independent;assert(bus.ConsumerMetrics("async-shared-consumer").inFlight==0);
 }

 {
  std::atomic<bool>entered{false},release{false};std::promise<EventResult>done;auto future=done.get_future();
  EventSubscriptionOptions limited;limited.consumerId="limited-async-consumer";limited.maxPendingDeliveries=1;
  auto sub=bus.Subscribe<LimitedAsyncEvent>([&](const LimitedAsyncEvent&){entered.store(true,std::memory_order_release);while(!release.load(std::memory_order_acquire))std::this_thread::yield();},limited);
  assert(bus.PublishAsync(LimitedAsyncEvent{},{},[&](const EventResult&r){done.set_value(r);}).status==EventStatus::AcceptedQueued);
  while(!entered.load(std::memory_order_acquire))std::this_thread::yield();
  auto overflow=bus.PublishAsync(LimitedAsyncEvent{});
  assert(overflow.status==EventStatus::ConsumerOverloaded);
  auto limitedMetrics=bus.ConsumerMetrics("limited-async-consumer");assert(limitedMetrics.inFlight==1&&limitedMetrics.pending==0);
  release.store(true,std::memory_order_release);assert(future.wait_for(std::chrono::seconds(2))==std::future_status::ready);
  assert(future.get().status==EventStatus::Delivered);(void)sub;
 }

 {
  EventBus queuedBus(EventBusConfig{EventQueuePolicy{8,QueueOverflow::RejectNewest},1,true});queuedBus.Router().SetAllowUnregisteredLocal(true);
  std::atomic<bool>entered{false},release{false};std::atomic<int>calls{0};std::promise<EventResult>firstDone,secondDone;auto firstFuture=firstDone.get_future();auto secondFuture=secondDone.get_future();
  EventSubscriptionOptions options;options.consumerId="queued-async-consumer";options.maxPendingDeliveries=2;
  auto subscription=queuedBus.Subscribe<QueuedAsyncEvent>([&](const QueuedAsyncEvent&){if(++calls==1){entered.store(true,std::memory_order_release);while(!release.load(std::memory_order_acquire))std::this_thread::yield();}},options);
  assert(queuedBus.PublishAsync(QueuedAsyncEvent{},{},[&](const EventResult&r){firstDone.set_value(r);}).status==EventStatus::AcceptedQueued);
  while(!entered.load(std::memory_order_acquire))std::this_thread::yield();
  assert(queuedBus.PublishAsync(QueuedAsyncEvent{},{},[&](const EventResult&r){secondDone.set_value(r);}).status==EventStatus::AcceptedQueued);
  auto queuedMetrics=queuedBus.ConsumerMetrics("queued-async-consumer");assert(queuedMetrics.inFlight==1&&queuedMetrics.pending==1);
  assert(queuedBus.PublishAsync(QueuedAsyncEvent{}).status==EventStatus::ConsumerOverloaded);
  release.store(true,std::memory_order_release);assert(firstFuture.wait_for(std::chrono::seconds(2))==std::future_status::ready);assert(secondFuture.wait_for(std::chrono::seconds(2))==std::future_status::ready);
  assert(firstFuture.get().status==EventStatus::Delivered&&secondFuture.get().status==EventStatus::Delivered&&calls==2);
  (void)subscription;queuedBus.Shutdown();
 }

 {
  // Async delivery is bound to the subscriber set captured when PublishAsync
  // accepts the event, not to subscribers registered while it waits in queue.
  EventBus snapshotBus(EventBusConfig{EventQueuePolicy{8,QueueOverflow::RejectNewest},1,true});
  snapshotBus.Router().SetAllowUnregisteredLocal(true);
  std::atomic<bool> blockerEntered{false},releaseBlocker{false};
  auto blocker=snapshotBus.Subscribe<AsyncSnapshotBlockerEvent>([&](const AsyncSnapshotBlockerEvent&){
   blockerEntered.store(true,std::memory_order_release);
   while(!releaseBlocker.load(std::memory_order_acquire))std::this_thread::yield();
  });
  std::atomic<int> originalCalls{0},lateCalls{0},replacementCalls{0};
  auto original=snapshotBus.Subscribe<AsyncSnapshotTargetEvent>([&](const AsyncSnapshotTargetEvent&){++originalCalls;});
  assert(snapshotBus.PublishAsync(AsyncSnapshotBlockerEvent{}).status==EventStatus::AcceptedQueued);
  while(!blockerEntered.load(std::memory_order_acquire))std::this_thread::yield();
  std::promise<EventResult> firstDone;auto firstFuture=firstDone.get_future();
  assert(snapshotBus.PublishAsync(AsyncSnapshotTargetEvent{},{},[&](const EventResult&r){firstDone.set_value(r);}).status==EventStatus::AcceptedQueued);
  auto late=snapshotBus.Subscribe<AsyncSnapshotTargetEvent>([&](const AsyncSnapshotTargetEvent&){++lateCalls;});
  releaseBlocker.store(true,std::memory_order_release);
  assert(firstFuture.wait_for(std::chrono::seconds(2))==std::future_status::ready);
  assert(firstFuture.get().status==EventStatus::Delivered);
  assert(originalCalls==1&&lateCalls==0);

  // A subscriber present in the captured set but cancelled before dispatch
  // must be skipped; a replacement registered afterward must not inherit it.
  original.Reset();
  blockerEntered.store(false,std::memory_order_release);
  releaseBlocker.store(false,std::memory_order_release);
  assert(snapshotBus.PublishAsync(AsyncSnapshotBlockerEvent{}).status==EventStatus::AcceptedQueued);
  while(!blockerEntered.load(std::memory_order_acquire))std::this_thread::yield();
  std::promise<EventResult> secondDone;auto secondFuture=secondDone.get_future();
  assert(snapshotBus.PublishAsync(AsyncSnapshotTargetEvent{},{},[&](const EventResult&r){secondDone.set_value(r);}).status==EventStatus::AcceptedQueued);
  late.Reset();
  auto replacement=snapshotBus.Subscribe<AsyncSnapshotTargetEvent>([&](const AsyncSnapshotTargetEvent&){++replacementCalls;});
  releaseBlocker.store(true,std::memory_order_release);
  assert(secondFuture.wait_for(std::chrono::seconds(2))==std::future_status::ready);
  assert(secondFuture.get().status==EventStatus::NoSubscribers);
  assert(originalCalls==1&&lateCalls==0&&replacementCalls==0);
  assert(snapshotBus.PublishAsync(AsyncSnapshotTargetEvent{}).status==EventStatus::AcceptedQueued);
  for(int i=0;i<2000&&replacementCalls.load(std::memory_order_acquire)==0;++i)
   std::this_thread::sleep_for(std::chrono::milliseconds(1));
  assert(replacementCalls==1);
  (void)blocker;(void)original;(void)replacement;
  snapshotBus.Shutdown();
 }

 // Regression: async dispatch must honor the exact selectedSlots snapshot captured
 // at enqueue time. Replacing a subscription while the worker is blocked must not
 // redirect an already accepted event to the replacement slot.
 {
  struct SnapshotGateEvent{}; struct SnapshotTargetEvent{};
  for(int repetition=0;repetition<32;++repetition){
   EventBus snapshotBus(EventBusConfig{EventQueuePolicy{8,QueueOverflow::RejectNewest},1,true});
   snapshotBus.Router().SetAllowUnregisteredLocal(true);
   std::atomic<bool> blockerEntered{false},releaseBlocker{false};
   auto blocker=snapshotBus.Subscribe<SnapshotGateEvent>([&](const SnapshotGateEvent&){
    blockerEntered.store(true,std::memory_order_release);
    while(!releaseBlocker.load(std::memory_order_acquire))std::this_thread::yield();
   });
   std::atomic<int> originalCalls{0},replacementCalls{0};
   auto original=snapshotBus.Subscribe<SnapshotTargetEvent>([&](const SnapshotTargetEvent&){++originalCalls;});
   assert(snapshotBus.PublishAsync(SnapshotGateEvent{}).status==EventStatus::AcceptedQueued);
   const auto gateDeadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
   while(!blockerEntered.load(std::memory_order_acquire)&&std::chrono::steady_clock::now()<gateDeadline)std::this_thread::yield();
   assert(blockerEntered.load(std::memory_order_acquire));
   std::promise<EventResult> capturedDone;auto capturedFuture=capturedDone.get_future();
   assert(snapshotBus.PublishAsync(SnapshotTargetEvent{},{},[&](const EventResult&r){capturedDone.set_value(r);}).status==EventStatus::AcceptedQueued);
   original.Reset();
   auto replacement=snapshotBus.Subscribe<SnapshotTargetEvent>([&](const SnapshotTargetEvent&){++replacementCalls;});
   releaseBlocker.store(true,std::memory_order_release);
   assert(capturedFuture.wait_for(std::chrono::seconds(2))==std::future_status::ready);
   assert(capturedFuture.get().status==EventStatus::NoSubscribers);
   assert(originalCalls.load()==0&&replacementCalls.load()==0);
   std::promise<EventResult> replacementDone;auto replacementFuture=replacementDone.get_future();
   assert(snapshotBus.PublishAsync(SnapshotTargetEvent{},{},[&](const EventResult&r){replacementDone.set_value(r);}).status==EventStatus::AcceptedQueued);
   assert(replacementFuture.wait_for(std::chrono::seconds(2))==std::future_status::ready);
   assert(replacementFuture.get().status==EventStatus::Delivered);
   assert(replacementCalls.load()==1);
   (void)blocker;(void)replacement;
   snapshotBus.Shutdown();
  }
 }
 bus.Middleware().Add([](const EventContext&,const EventNext&next){return next();});
 assert(bus.Snapshot().subscriptions>=2);
 bus.Shutdown(true);assert(bus.Snapshot().state==EventBusState::Stopped);
 EventRetryPolicy retry;assert(retry.Valid());assert(retry.DelayFor(2)>=retry.DelayFor(1));
 DeadLetterQueue dlq(2);assert(dlq.Push(DeadLetter{NextEventId(),"Ping","listener failure",1}));assert(dlq.Size()==1);
 std::vector<std::byte> payload{std::byte{1},std::byte{2}},frame;Distributed::FrameHeader h;h.sequence=1;assert(Distributed::EncodeFrame(h,payload,frame,128));
 Distributed::FrameHeader decoded;std::span<const std::byte> view;assert(Distributed::DecodeFrame(frame,decoded,view,128));assert(view.size()==2);
}
