#pragma once
#include "../EventBusTypes.hpp"
#include "detail/SubscriptionRegistry.hpp"
#include "detail/DispatchEngine.hpp"
#include "detail/DurableDelivery.hpp"
#include "detail/DistributedGateway.hpp"
#include "detail/LifecycleCoordinator.hpp"
#include "../EventBusConfig.hpp"
#include "../EventContext.hpp"
#include "../EventHistory.hpp"
#include "../EventMetrics.hpp"
#include "../EventMiddlewarePipeline.hpp"
#include "../EventQueue.hpp"
#include "../EventResult.hpp"
#include "../EventSchemaRegistry.hpp"
#include "../EventSubscription.hpp"
#include "../EventSubscriptionOptions.hpp"
#include "../EventRouter.hpp"
#include "../EventOutbox.hpp"
#include "../EventDeliveryExecutor.hpp"
#include "../EventCheckpointStore.hpp"
#include "../Distributed/DistributedEventNode.hpp"
#include "../Distributed/DistributedEventEnvelope.hpp"
#include "../Distributed/DistributedOutboxSender.hpp"
#include "../Distributed/DistributedEventAcknowledgement.hpp"
#include "../Distributed/PeerStateStore.hpp"
#include "../EventDeadLetterStore.hpp"
#include "../EventRetryPolicy.hpp"
#include "../DistributedOutboxRetryWorker.hpp"
#include "../EventSerializer.hpp"
#include "../TransactionalEventConsumer.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <concepts>
#include <deque>
#include <functional>
#include <memory>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <span>
#include <string_view>
#include <thread>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>
namespace GPlatform::Events::Detail {
class EventBusCore {
 using ConsumerBudget = SubscriptionRegistry::ConsumerBudget;
 using Slot = SubscriptionRegistry::Slot;
 struct ConsumerBudget{std::shared_ptr<std::recursive_mutex> gate=std::make_shared<std::recursive_mutex>();std::condition_variable_any idle;std::size_t inFlight=0,asyncInFlight=0,asyncQueued=0,maxInFlight=16,maxAsyncInFlight=1,maxPendingDeliveries=128;std::uint64_t nextAdmissionTicket=0;std::deque<std::uint64_t>waiting;std::atomic<std::uint64_t>delivered{0},failed{0},admissionRejected{0},slowCallbacks{0};};
 struct AsyncReservationLease{std::vector<std::shared_ptr<ConsumerBudget>>budgets;~AsyncReservationLease(){for(auto&budget:budgets){std::scoped_lock lock(*budget->gate);if(budget->asyncQueued)--budget->asyncQueued;budget->idle.notify_all();}}};
 struct Slot{std::shared_ptr<std::atomic_bool> active=std::make_shared<std::atomic_bool>(true);std::shared_ptr<ConsumerBudget> budget;std::shared_ptr<std::recursive_mutex> gate=std::make_shared<std::recursive_mutex>();std::condition_variable_any idle;std::atomic_bool paused{false};std::size_t inFlight=0;std::uint64_t nextAdmissionTicket=0;std::deque<std::uint64_t>waiting;std::function<void(const void*,const EventContext&)> callback;std::function<bool(const void*)> filter;EventSubscriptionOptions options;};
 struct State{
  EventBusConfig config;
  SubscriptionRegistry subscriptionRegistry;
  DispatchEngine dispatchEngine;
  DurableDelivery durableDelivery;
  DistributedGateway distributedGateway;
  LifecycleCoordinator lifecycleCoordinator;
  EventMetrics metrics;
  EventSchemaRegistry schemas;
  EventMiddlewarePipeline middleware;
  EventHistory history;
  mutable std::mutex& mutex;
  std::unordered_map<std::type_index,std::vector<std::shared_ptr<Slot>>>& slots;
  std::unordered_map<std::string,std::weak_ptr<ConsumerBudget>>& consumerBudgets;
  EventQueue& queue;
  std::atomic<EventBusState>& lifecycle;
  std::atomic_bool& stopping;
  std::atomic<std::size_t>& pendingTasks;
  std::atomic<std::size_t>& activeDispatches;
  std::mutex& drainMutex;
  std::timed_mutex& shutdownMutex;
  std::condition_variable& drained;
  std::vector<std::thread>& workers;
  std::atomic<std::size_t>& workersExited;
  std::size_t& configuredWorkers;
  std::mutex& retryWorkersMutex;
  std::unordered_map<EventOutbox*,std::shared_ptr<DistributedOutboxRetryWorker>>& retryWorkers;
  EventRouter& router;
  explicit State(EventBusConfig c)
   :config(std::move(c)),dispatchEngine(config.queue,config.workerCount),history(config.historyCapacity),
    mutex(subscriptionRegistry.mutex),slots(subscriptionRegistry.slots),consumerBudgets(subscriptionRegistry.consumerBudgets),
    queue(dispatchEngine.queue),lifecycle(lifecycleCoordinator.lifecycle),stopping(lifecycleCoordinator.stopping),
    pendingTasks(dispatchEngine.pendingTasks),activeDispatches(dispatchEngine.activeDispatches),
    drainMutex(dispatchEngine.drainMutex),shutdownMutex(lifecycleCoordinator.shutdownMutex),drained(dispatchEngine.drained),
    workers(dispatchEngine.workers),workersExited(dispatchEngine.workersExited),configuredWorkers(dispatchEngine.configuredWorkers),
    retryWorkersMutex(durableDelivery.mutex),retryWorkers(durableDelivery.workers),router(distributedGateway.router){}
 };
public:
 explicit EventBusCore(EventBusConfig config={}):state_(std::make_shared<State>(std::move(config))){if(!state_->config.Valid())throw std::invalid_argument("Invalid event bus configuration");if(state_->config.requirePersistentRoutePolicies){std::string error;bool ready=false;try{ready=state_->config.routePolicyBootstrap(state_->router,error);}catch(const std::exception&e){error=e.what();}catch(...){error="Route policy bootstrap threw an unknown exception";}if(!ready||!state_->router.PersistenceHealthy())throw std::invalid_argument(error.empty()?"Persistent route policy bootstrap failed or journal is unhealthy":error);}state_->lifecycle=EventBusState::Running;try{for(std::size_t i=0;i<state_->config.workerCount;++i)state_->workers.emplace_back([s=state_]{Worker(s);});}catch(...){state_->stopping=true;state_->queue.Close(false);for(auto&w:state_->workers)if(w.joinable())w.join();throw;}}
 EventBusCore(const EventBusCore&)=delete;EventBusCore&operator=(const EventBusCore&)=delete;~EventBusCore(){
  if(dispatchDepth_==0){Shutdown(true);return;}
  std::unique_lock shutdown(state_->shutdownMutex);
  if(state_->lifecycleCoordinator.BeginStopping()){const auto cancelled=state_->queue.Close(true);if(cancelled){state_->pendingTasks-=cancelled;state_->metrics.Cancelled(cancelled);NotifyDrained(state_);}}
  (void)StopRetryWorkersUntil(state_,std::chrono::steady_clock::time_point::max());
  for(auto&worker:state_->workers)if(worker.joinable())SubmitThreadForJoin(std::move(worker));
  state_->workers.clear();state_->lifecycle=EventBusState::Stopped;
 }
 // Starts one durable retry loop per Outbox and stops it with this EventBus.
 // Cancellable Sender receives a stop token and absolute deadline; LegacySender is compatibility-only and cannot interrupt an already-blocked callback.
 // Safe ownership API: senderLifetime must own every object referenced by Sender/Exhausted
 // (for example Node, SecurityProvider, transport and dead-letter storage).
 std::shared_ptr<DistributedOutboxRetryWorker> StartDistributedOutboxRetry(
  std::shared_ptr<EventOutbox> outbox,std::shared_ptr<void> senderLifetime,
  DistributedOutboxRetryWorker::Sender sender,EventRetryPolicy policy={},
  std::chrono::milliseconds ackTimeout=std::chrono::seconds(3),
  DistributedOutboxRetryWorker::Exhausted exhausted={},
  std::chrono::milliseconds pollInterval=std::chrono::milliseconds(50)){
  if(!outbox||!senderLifetime)return{};
  std::scoped_lock lock(state_->retryWorkersMutex);
  if(state_->stopping.load(std::memory_order_acquire))return{};
  auto existing=state_->retryWorkers.find(outbox.get());
  if(existing!=state_->retryWorkers.end())return existing->second;
  auto worker=std::make_shared<DistributedOutboxRetryWorker>(outbox,std::move(senderLifetime),std::move(sender),policy,ackTimeout,std::move(exhausted),pollInterval);
  state_->retryWorkers.emplace(outbox.get(),worker);return worker;
 }
 std::shared_ptr<DistributedOutboxRetryWorker> StartDistributedOutboxRetry(
  std::shared_ptr<EventOutbox> outbox,std::shared_ptr<void> senderLifetime,
  DistributedOutboxRetryWorker::LegacySender sender,EventRetryPolicy policy={},
  std::chrono::milliseconds ackTimeout=std::chrono::seconds(3),
  DistributedOutboxRetryWorker::Exhausted exhausted={},
  std::chrono::milliseconds pollInterval=std::chrono::milliseconds(50)){
  if(!outbox||!senderLifetime)return{};
  std::scoped_lock lock(state_->retryWorkersMutex);
  if(state_->stopping.load(std::memory_order_acquire))return{};
  auto existing=state_->retryWorkers.find(outbox.get());
  if(existing!=state_->retryWorkers.end())return existing->second;
  auto worker=std::make_shared<DistributedOutboxRetryWorker>(outbox,std::move(senderLifetime),std::move(sender),policy,ackTimeout,std::move(exhausted),pollInterval);
  state_->retryWorkers.emplace(outbox.get(),worker);return worker;
 }
 [[deprecated("Use the shared-ownership overload with an explicit senderLifetime")]]
 std::shared_ptr<DistributedOutboxRetryWorker> StartDistributedOutboxRetry(
  EventOutbox&outbox,DistributedOutboxRetryWorker::Sender sender,EventRetryPolicy policy={},
  std::chrono::milliseconds ackTimeout=std::chrono::seconds(3),
  DistributedOutboxRetryWorker::Exhausted exhausted={},
  std::chrono::milliseconds pollInterval=std::chrono::milliseconds(50)){
  std::scoped_lock lock(state_->retryWorkersMutex);
  if(state_->stopping.load(std::memory_order_acquire))return{};
  auto existing=state_->retryWorkers.find(&outbox);
  if(existing!=state_->retryWorkers.end())return existing->second;
  auto worker=std::make_shared<DistributedOutboxRetryWorker>(outbox,std::move(sender),policy,ackTimeout,std::move(exhausted),pollInterval);
  state_->retryWorkers.emplace(&outbox,worker);return worker;
 }
 [[deprecated("Use the shared-ownership overload with an explicit senderLifetime")]]
 std::shared_ptr<DistributedOutboxRetryWorker> StartDistributedOutboxRetry(
  EventOutbox&outbox,DistributedOutboxRetryWorker::LegacySender sender,EventRetryPolicy policy={},
  std::chrono::milliseconds ackTimeout=std::chrono::seconds(3),
  DistributedOutboxRetryWorker::Exhausted exhausted={},
  std::chrono::milliseconds pollInterval=std::chrono::milliseconds(50)){
  std::scoped_lock lock(state_->retryWorkersMutex);
  if(state_->stopping.load(std::memory_order_acquire))return{};
  auto existing=state_->retryWorkers.find(&outbox);
  if(existing!=state_->retryWorkers.end())return existing->second;
  auto worker=std::make_shared<DistributedOutboxRetryWorker>(outbox,std::move(sender),policy,ackTimeout,std::move(exhausted),pollInterval);
  state_->retryWorkers.emplace(&outbox,worker);return worker;
 }
 template<class T,class F>EventSubscription Subscribe(F&& fn,EventSubscriptionOptions o={}){return SubscribeImpl<T>(std::forward<F>(fn),std::move(o),[](const void*){return true;});}
 // At-least-once delivery backed by an application-owned atomic transaction.
 // The adapter must atomically commit its side effect and its own durable cursor.
 // This avoids pretending that callback + EventCheckpointStore is exactly-once.
 template<class T>
 EventSubscription SubscribeTransactional(std::shared_ptr<TransactionalEventConsumer<T>> consumer,
                                          EventSubscriptionOptions options={}) {
  if(!consumer)throw std::invalid_argument("Transactional subscription requires a consumer adapter");
  return Subscribe<T>([consumer=std::move(consumer)](const T& event,const EventContext& context) {
   std::string error;
   if(!consumer->ProcessAndCommit(event,context,error))
    throw std::runtime_error(error.empty()?"Transactional consumer did not commit":error);
  },std::move(options));
 }
 template<class T,class F>EventSubscription SubscribeCheckpointed(
  std::string consumerId,EventCheckpointStore&checkpoints,F&&fn,EventSubscriptionOptions options={}){
  if(consumerId.empty())throw std::invalid_argument("Checkpointed subscription requires a consumer identity");
  using L=std::decay_t<F>;
  static_assert(std::is_invocable_v<L&,const T&>||std::is_invocable_v<L&,const T&,const EventContext&>);
  options.consumerId=consumerId;
  auto listener=std::make_shared<L>(std::forward<F>(fn));
  auto checkpointHandle=checkpoints.GetHandle();
  if(!checkpointHandle)throw std::invalid_argument("Checkpointed subscription requires a live checkpoint store");
  auto serial=std::make_shared<std::mutex>();
  return SubscribeImpl<T>([listener,checkpointHandle=std::move(checkpointHandle),consumerId,serial](const T&event,const EventContext&context){
    if(!context.sequence)throw std::runtime_error("Checkpointed delivery requires a non-zero event sequence");
    std::scoped_lock lock(*serial);
    const CheckpointKey checkpointKey{consumerId,context.eventType,context.tenantId,context.workspaceId,context.projectId,context.channel,context.partitionKey};
    if(!checkpointKey.Valid())throw std::runtime_error("Checkpointed delivery requires a valid consumer, event type, and stream scope");
    const auto checkpoint=checkpointHandle.Get(checkpointKey);
    if(checkpoint&&context.sequence<=*checkpoint)return;
    if constexpr(std::is_invocable_v<L&,const T&,const EventContext&>)std::invoke(*listener,event,context);
    else std::invoke(*listener,event);
    if(!checkpointHandle.Commit(checkpointKey,context.sequence))
      throw std::runtime_error("Consumer checkpoint could not be committed after delivery");
  },std::move(options),[](const void*){return true;});
 }
 template<class T,class P,class F>EventSubscription SubscribeFiltered(P predicate,F&& fn,EventSubscriptionOptions o={}){return SubscribeImpl<T>(std::forward<F>(fn),std::move(o),[predicate=std::move(predicate)](const void*p)mutable{return predicate(*static_cast<const T*>(p));});}
 template<class T>EventResult Publish(const T& e,EventContext c={},EventPrincipal p={}){c.MarkPublished();return Dispatch<T>(state_,e,c,std::move(p),false);}
 template<class T>EventResult PublishAsync(T e,EventContext c={},std::function<void(const EventResult&)> completion={},EventPrincipal p={}){
  auto s=state_;if(s->stopping.load())return EventResult::Failure(EventStatus::Stopped,"Event bus is stopping");c.MarkPublished();auto schema=s->schemas.Descriptor<T>(c.schemaVersion);if(c.classification>=DataClassification::Confidential&&!schema)return EventResult::Failure(EventStatus::ValidationFailed,"Confidential events require a registered schema");if(s->config.requireRegisteredSchemas&&!schema)return EventResult::Failure(EventStatus::ValidationFailed,"No registered schema for asynchronous event");if((c.classification>=DataClassification::Confidential||(schema&&schema->classification>=DataClassification::Confidential))&&!s->config.accessController)return EventResult::Failure(EventStatus::Unauthorized,"Confidential/restricted asynchronous events require an access controller");if(schema){if(c.eventType.empty())c.eventType=schema->name;if(c.eventType!=schema->name||c.MetadataBytes()>schema->maxContextBytes||c.classification<schema->classification)return EventResult::Failure(EventStatus::ValidationFailed,"Asynchronous event violates its registered schema context policy");}std::string contextError;if(!c.Validate(contextError,s->config.requireSource))return EventResult::Failure(EventStatus::ValidationFailed,contextError);std::vector<std::string>routeFields;if(schema)for(const auto&field:schema->fields)routeFields.push_back(field.name);auto routeDecision=s->distributedGateway.Explain(std::type_index(typeid(T)),c,static_cast<unsigned>(c.classification)>=static_cast<unsigned>(DataClassification::Confidential),routeFields,true);if(!routeDecision.allowed)return EventResult::Failure(EventStatus::Rejected,routeDecision.reason);const auto queuePriority=static_cast<EventPriority>(c.priority);std::vector<std::shared_ptr<Slot>>slotSnapshot;{std::scoped_lock lock(s->mutex);auto i=s->slots.find(typeid(T));if(i!=s->slots.end())slotSnapshot=i->second;}
  std::vector<std::shared_ptr<ConsumerBudget>>budgets;for(const auto&slot:slotSnapshot)if(slot->active->load(std::memory_order_acquire)&&!slot->paused.load(std::memory_order_acquire)&&Matches(slot->options,c)&&std::none_of(budgets.begin(),budgets.end(),[&](const auto&b){return b.get()==slot->budget.get();}))budgets.push_back(slot->budget);
  auto lease=std::make_shared<AsyncReservationLease>();lease->budgets.reserve(budgets.size());std::vector<const ConsumerBudget*>saturated;for(const auto&budget:budgets){std::unique_lock lock(*budget->gate);if(budget->asyncQueued+budget->waiting.size()>=budget->maxPendingDeliveries){budget->admissionRejected.fetch_add(1,std::memory_order_relaxed);s->metrics.ConsumerAdmissionRejected();saturated.push_back(budget.get());continue;}++budget->asyncQueued;lease->budgets.push_back(budget);}const bool preRejectedConsumer=!saturated.empty();if(preRejectedConsumer){std::erase_if(slotSnapshot,[&](const auto&slot){return std::find(saturated.begin(),saturated.end(),slot->budget.get())!=saturated.end();});if(lease->budgets.empty()){lease.reset();return EventResult::Failure(EventStatus::ConsumerOverloaded,"All matching consumer scopes exceeded their pending-delivery limits");}}auto payload=std::make_shared<T>(std::move(e));auto seq=c.sequence;s->pendingTasks++;
  std::size_t dropped=0;auto pushed=s->queue.PushFor([s,payload,c=std::move(c),p=std::move(p),completion=std::move(completion),slotSnapshot=std::move(slotSnapshot),lease=std::move(lease),preRejectedConsumer]()mutable{PendingGuard pending(s);(void)lease;auto r=Dispatch<T>(s,*payload,c,std::move(p),true,false,false,preRejectedConsumer,&slotSnapshot);if(completion){CallbackDepthGuard scope;try{completion(r);}catch(...){s->metrics.Failed();}}},s->config.enqueueTimeout,queuePriority,&dropped);
  if(dropped){s->pendingTasks.fetch_sub(dropped);s->metrics.Cancelled(dropped);NotifyDrained(s);}
  if(pushed!=QueuePushStatus::Accepted){s->pendingTasks--;NotifyDrained(s);auto status=pushed==QueuePushStatus::TimedOut?EventStatus::QueueTimeout:(pushed==QueuePushStatus::Closed?EventStatus::Stopped:EventStatus::QueueFull);return EventResult::Failure(status,"Event queue rejected publication");}
  s->metrics.Queued();return{EventStatus::AcceptedQueued,0,"accepted into asynchronous queue",seq};
 }
 template<class T>EventResult PublishDurable(const T&e,EventContext c,EventOutbox&outbox,const EventSerializer<T>&serializer,EventPrincipal p={}){
  if(!c.sequence)c.sequence=c.id.value;c.MarkPublished();if(c.eventType.empty()){auto d=state_->schemas.Descriptor<T>(c.schemaVersion);if(d)c.eventType=d->name;}if(c.eventType.empty())return EventResult::Failure(EventStatus::ValidationFailed,"Durable publication requires a stable event type");
  auto d=state_->schemas.Descriptor<T>(c.schemaVersion);if((static_cast<unsigned>(c.classification)>=static_cast<unsigned>(DataClassification::Confidential)||(d&&static_cast<unsigned>(d->classification)>=static_cast<unsigned>(DataClassification::Confidential)))&&!state_->config.accessController)return EventResult::Failure(EventStatus::Unauthorized,"Confidential/restricted durable events require an access controller");if(static_cast<unsigned>(c.classification)>=static_cast<unsigned>(DataClassification::Confidential)&&!d)return EventResult::Failure(EventStatus::ValidationFailed,"Confidential events require a registered schema and consumer policy");if(state_->config.requireRegisteredSchemas&&!d)return EventResult::Failure(EventStatus::ValidationFailed,"No registered schema for durable event");if(d&&c.eventType!=d->name)return EventResult::Failure(EventStatus::ValidationFailed,"Durable event type does not match its registered schema");std::vector<std::string>routeFields;if(d)for(const auto&field:d->fields)routeFields.push_back(field.name);auto routeDecision=state_->distributedGateway.Explain(std::type_index(typeid(T)),c,static_cast<unsigned>(c.classification)>=static_cast<unsigned>(DataClassification::Confidential),routeFields,true);if(!routeDecision.allowed)return EventResult::Failure(EventStatus::Rejected,routeDecision.reason);
  std::string error;if(!c.Validate(error,state_->config.requireSource))return EventResult::Failure(EventStatus::ValidationFailed,error);if(d&&(c.MetadataBytes()>d->maxContextBytes||static_cast<unsigned>(c.classification)<static_cast<unsigned>(d->classification)))return EventResult::Failure(EventStatus::ValidationFailed,"Event context or classification violates schema policy");
  bool producerAuthenticated=false;if(state_->config.accessController){if(!state_->config.accessController->Authenticate(p,error))return EventResult::Failure(EventStatus::Unauthorized,error.empty()?"Producer authentication failed":error);if(state_->config.requireAuthenticatedProducer&&!p.authenticated)return EventResult::Failure(EventStatus::Unauthorized,"Producer identity is not authenticated");EventAuthorizationRequest request;request.operation=EventOperation::Publish;request.principal=p;request.eventType=c.eventType;request.channel=c.channel;if(d)request.schemaOwner=d->owner;request.context=c;if(!state_->config.accessController->Authorize(request,error))return EventResult::Failure(EventStatus::Unauthorized,error.empty()?"Producer is not authorized":error);producerAuthenticated=true;}else if(state_->config.requireAuthenticatedProducer)return EventResult::Failure(EventStatus::Unauthorized,"Authenticated publishing requires an access controller");if(state_->config.validateSchemas&&!state_->schemas.Validate(e,c.schemaVersion,error))return EventResult::Failure(EventStatus::ValidationFailed,error);
  std::vector<std::byte> bytes;try{if(!serializer.Encode(e,bytes,error))return EventResult::Failure(EventStatus::ValidationFailed,error.empty()?"Event serialization failed":error);}catch(...){return EventResult::Failure(EventStatus::ValidationFailed,"Event serializer threw an exception");}
  if(d&&bytes.size()>d->maxPayloadBytes)return EventResult::Failure(EventStatus::ValidationFailed,"Event payload exceeds registered schema size limit");
  OutboxEvent item;item.id=c.id;item.type=c.eventType;item.source=c.source;item.producerId=c.producerId;item.tenantId=c.tenantId;item.workspaceId=c.workspaceId;item.projectId=c.projectId;item.channel=c.channel;item.partitionKey=c.partitionKey;item.idempotencyKey=c.idempotencyKey;item.traceIdHex=c.traceIdHex;item.spanId=c.spanId;item.parentSpanId=c.parentSpanId;item.schemaVersion=c.schemaVersion;item.correlationId=c.correlationId;item.causationId=c.causationId.value;item.sequence=c.sequence?c.sequence:c.id.value;item.createdAtUnixMs=std::chrono::duration_cast<std::chrono::milliseconds>(c.createdAt.time_since_epoch()).count();item.publishedAtUnixMs=std::chrono::duration_cast<std::chrono::milliseconds>(c.publishedAtUtc.time_since_epoch()).count();item.traceFlags=c.traceFlags;item.priority=c.priority;item.classification=static_cast<std::uint8_t>(c.classification);if(d&&!SetRetentionExpiry(&*d,item.createdAtUnixMs,item.expiresAtUnixMs))return EventResult::Failure(EventStatus::ValidationFailed,"Schema retention expiry exceeds timestamp range");item.payload=std::move(bytes);
  const auto beforeStorage=state_->middleware.Execute(EventMiddlewarePhase::BeforeStorage,c,[]{return EventResult{};});
  if(!beforeStorage.Accepted())return beforeStorage;
  if(!state_->metrics.Measure(EventLatencyKind::StorageFlush,[&]{return outbox.Append(std::move(item));}))return EventResult::Failure(EventStatus::StorageFailed,"Event outbox could not persist the event");
  const auto afterStorage=state_->middleware.Execute(EventMiddlewarePhase::AfterStorage,c,[]{return EventResult{};});
  if(!afterStorage.Accepted())return{EventStatus::Stored,0,"Event is durable; post-storage middleware rejected further processing: "+afterStorage.message,c.sequence};
  auto r=Dispatch<T>(state_,e,c,std::move(p),false,producerAuthenticated,producerAuthenticated);if(r.status==EventStatus::Unauthorized)return{EventStatus::Stored,0,"Durable event remains pending because no authorized consumer is available",c.sequence};
  if(r.status==EventStatus::Delivered){if(state_->metrics.Measure(EventLatencyKind::StorageFlush,[&]{return outbox.Acknowledge(c.id);}))return r;return EventResult::Failure(EventStatus::StorageFailed,"Delivery completed and acknowledgement was recorded, but payload compaction is pending; retry Outbox maintenance");}
  if(r.status==EventStatus::NoSubscribers||r.status==EventStatus::SchemaIncompatible)return{EventStatus::Stored,0,"Event is durable and awaiting a compatible subscriber",c.sequence};return r;
 }
 bool DeleteDurableEvent(EventOutbox&outbox,EventId id,EventPrincipal principal,std::string&error){
  if(!id||!state_->config.accessController){error="Durable deletion requires an authenticated access controller";return false;}
  auto pending=outbox.Pending();auto item=std::find_if(pending.begin(),pending.end(),[&](const auto&e){return e.id==id;});
  if(item==pending.end()){error="Durable event is not pending";return false;}
  auto schema=state_->schemas.Find(item->type,item->schemaVersion);
  if(!schema||schema->deletionPolicy!=EventDeletionPolicy::DeleteOnRequest){error="Schema does not permit request-driven deletion";return false;}
  if(!state_->config.accessController->Authenticate(principal,error))return false;
  EventContext context;context.id=item->id;context.eventType=item->type;context.source=item->source;context.producerId=item->producerId;context.tenantId=item->tenantId;context.workspaceId=item->workspaceId;context.projectId=item->projectId;context.channel=item->channel;context.partitionKey=item->partitionKey;context.schemaVersion=item->schemaVersion;context.classification=static_cast<DataClassification>(item->classification);
  EventAuthorizationRequest request;request.operation=EventOperation::Delete;request.principal=principal;request.eventType=item->type;request.channel=item->channel;request.schemaOwner=schema->owner;request.context=context;
  if(!state_->config.accessController->Authorize(request,error)){Audit(state_,{EventOperation::Delete,id,item->type,principal.subject,item->source,item->tenantId,item->workspaceId,item->channel,"denied",error,std::chrono::system_clock::now(),static_cast<DataClassification>(item->classification)});return false;}
  if(!outbox.Acknowledge(id)){auto stillPending=outbox.Pending();if(std::any_of(stillPending.begin(),stillPending.end(),[&](const auto&entry){return entry.id==id;})){error="Durable deletion journal commit failed";Audit(state_,{EventOperation::Delete,id,item->type,principal.subject,item->source,item->tenantId,item->workspaceId,item->channel,"failed",error,std::chrono::system_clock::now(),static_cast<DataClassification>(item->classification)});return false;}}std::string compactionError;if(!outbox.RetentionCompactionHealthy()&&!outbox.CompactRetention(compactionError)){error="Deletion was recorded, but payload compaction is pending: "+compactionError;Audit(state_,{EventOperation::Delete,id,item->type,principal.subject,item->source,item->tenantId,item->workspaceId,item->channel,"failed",error,std::chrono::system_clock::now(),static_cast<DataClassification>(item->classification)});return false;}
  Audit(state_,{EventOperation::Delete,id,item->type,principal.subject,item->source,item->tenantId,item->workspaceId,item->channel,"deleted",{},std::chrono::system_clock::now(),static_cast<DataClassification>(item->classification)});return true;
 }
 template<class T>EventResult PublishDistributed(
  const T&event,EventContext c,Distributed::Node&node,std::string_view peer,std::string_view topic,
  std::span<const std::byte>proof,const EventSerializer<T>&serializer,std::string&error,EventPrincipal principal={}){
  if(!node.Valid())return EventResult::Failure(EventStatus::TransportFailed,"Distributed node is not ready");
  if(!c.sequence)return EventResult::Failure(EventStatus::ValidationFailed,"Distributed publication requires an explicit monotonic sequence");c.MarkPublished();auto schema=state_->schemas.Descriptor<T>(c.schemaVersion);if((static_cast<unsigned>(c.classification)>=static_cast<unsigned>(DataClassification::Confidential)||(schema&&static_cast<unsigned>(schema->classification)>=static_cast<unsigned>(DataClassification::Confidential)))&&!state_->config.accessController)return EventResult::Failure(EventStatus::Unauthorized,"Confidential/restricted distributed events require an access controller");
  if(static_cast<unsigned>(c.classification)>=static_cast<unsigned>(DataClassification::Confidential)&&!schema)return EventResult::Failure(EventStatus::ValidationFailed,"Confidential events require a registered schema and consumer policy");if(state_->config.requireRegisteredSchemas&&!schema)return EventResult::Failure(EventStatus::ValidationFailed,"No registered event schema");
  if(schema){if(c.eventType.empty())c.eventType=schema->name;if(c.MetadataBytes()>schema->maxContextBytes)return EventResult::Failure(EventStatus::ValidationFailed,"Event context exceeds registered schema metadata budget");if(c.eventType!=schema->name)return EventResult::Failure(EventStatus::ValidationFailed,"Event type does not match its schema");}
  if(c.eventType.empty())return EventResult::Failure(EventStatus::Rejected,"Distributed event type is empty");std::vector<std::string>routeFields;if(schema)for(const auto&field:schema->fields)routeFields.push_back(field.name);auto routeDecision=state_->router.Explain(std::type_index(typeid(T)),c,true,routeFields,true);if(!routeDecision.allowed)return EventResult::Failure(EventStatus::Rejected,routeDecision.reason);
  if(!c.Validate(error,state_->config.requireSource))return EventResult::Failure(EventStatus::ValidationFailed,error);
  if(state_->config.accessController){if(!state_->config.accessController->Authenticate(principal,error))return EventResult::Failure(EventStatus::Unauthorized,error);if(state_->config.requireAuthenticatedProducer&&!principal.authenticated)return EventResult::Failure(EventStatus::Unauthorized,"Producer identity is not authenticated");EventAuthorizationRequest q;q.operation=EventOperation::Publish;q.principal=principal;q.eventType=c.eventType;q.channel=c.channel;if(schema)q.schemaOwner=schema->owner;q.context=c;if(!state_->config.accessController->Authorize(q,error))return EventResult::Failure(EventStatus::Unauthorized,error);}
  else if(state_->config.requireAuthenticatedProducer)return EventResult::Failure(EventStatus::Unauthorized,"Distributed publishing requires authenticated producer identity");
  if(state_->config.validateSchemas&&!state_->schemas.Validate(event,c.schemaVersion,error))return EventResult::Failure(EventStatus::ValidationFailed,error);
  std::vector<std::byte>payload;try{if(!serializer.Encode(event,payload,error))return EventResult::Failure(EventStatus::ValidationFailed,error);}catch(...){return EventResult::Failure(EventStatus::ValidationFailed,"Event serializer threw an exception");}
  if(schema&&(payload.size()>schema->maxPayloadBytes||c.MetadataBytes()>schema->maxContextBytes||static_cast<unsigned>(c.classification)<static_cast<unsigned>(schema->classification)))return EventResult::Failure(EventStatus::ValidationFailed,"Payload exceeds schema policy");
  Distributed::EventEnvelope envelope;envelope.id=c.id;envelope.sequence=c.sequence;envelope.schemaVersion=c.schemaVersion;
  envelope.correlationId=c.correlationId;envelope.causationId=c.causationId.value;
  envelope.createdAtUnixMs=std::chrono::duration_cast<std::chrono::milliseconds>(c.createdAt.time_since_epoch()).count();
  envelope.publishedAtUnixMs=std::chrono::duration_cast<std::chrono::milliseconds>(c.publishedAtUtc.time_since_epoch()).count();
  envelope.traceFlags=c.traceFlags;envelope.priority=c.priority;envelope.classification=static_cast<std::uint8_t>(c.classification);
  envelope.type=c.eventType;envelope.source=c.source;envelope.producerId=c.producerId;envelope.tenantId=c.tenantId;
  envelope.workspaceId=c.workspaceId;envelope.projectId=c.projectId;envelope.channel=c.channel;envelope.partitionKey=c.partitionKey;
  envelope.idempotencyKey=c.idempotencyKey;envelope.traceIdHex=c.traceIdHex;envelope.spanId=c.spanId;
  envelope.parentSpanId=c.parentSpanId;envelope.payload=std::move(payload);
  std::vector<std::byte>body,frame;constexpr std::size_t maxFrame=64u*1024u*1024u;
  if(!Distributed::EncodeEventEnvelope(envelope,body,maxFrame))return EventResult::Failure(EventStatus::ValidationFailed,"Distributed event envelope exceeds protocol bounds");
  Distributed::FrameHeader header;header.sequence=c.sequence;header.flags=2;
  auto result=state_->middleware.Execute(EventMiddlewarePhase::BeforeDelivery,c,[&]() {
    if(!Distributed::EncodeFrame(header,body,frame,maxFrame)||!node.Send(peer,topic,proof,frame,error))
      return EventResult::Failure(EventStatus::TransportFailed,error.empty()?"Distributed transport rejected the event":error);
    return EventResult{EventStatus::Accepted,0,"Transport accepted the frame; remote consumer delivery is not acknowledged",c.sequence};
  });if(result.status==EventStatus::TransportFailed)state_->metrics.SetTransportHealth(false);else if(result.status==EventStatus::Accepted)state_->metrics.SetTransportHealth(true);return result;
 }
 template<class T>EventResult PublishDistributedDurable(const T&event,EventContext c,EventOutbox&outbox,
  Distributed::Node&node,std::string_view peer,std::string_view topic,std::span<const std::byte>proof,
  const EventSerializer<T>&serializer,std::string&error,EventPrincipal principal={},EventRetryPolicy retryPolicy={},std::chrono::milliseconds ackTimeout=std::chrono::seconds(3)){
  if(!node.Valid()||!c.id||!c.sequence)return EventResult::Failure(EventStatus::ValidationFailed,"Durable distributed publication requires a valid node, event ID, and explicit sequence");
  c.MarkPublished();
  if(c.eventType.empty()){auto d=state_->schemas.Descriptor<T>(c.schemaVersion);if(d)c.eventType=d->name;}
  std::vector<std::byte>payload;try{if(!serializer.Encode(event,payload,error))return EventResult::Failure(EventStatus::ValidationFailed,error.empty()?"Serialization failed":error);}catch(...){return EventResult::Failure(EventStatus::ValidationFailed,"Serializer threw");}
  auto schema=state_->schemas.Descriptor<T>(c.schemaVersion);if((static_cast<unsigned>(c.classification)>=static_cast<unsigned>(DataClassification::Confidential)||(schema&&static_cast<unsigned>(schema->classification)>=static_cast<unsigned>(DataClassification::Confidential)))&&!state_->config.accessController)return EventResult::Failure(EventStatus::Unauthorized,"Confidential/restricted distributed durable events require an access controller");
  if(static_cast<unsigned>(c.classification)>=static_cast<unsigned>(DataClassification::Confidential)&&!schema)return EventResult::Failure(EventStatus::ValidationFailed,"Confidential events require a registered schema and consumer policy");
  if(state_->config.requireRegisteredSchemas&&!schema)return EventResult::Failure(EventStatus::ValidationFailed,"No registered event schema");
  if(schema&&(c.eventType!=schema->name||payload.size()>schema->maxPayloadBytes||c.MetadataBytes()>schema->maxContextBytes||static_cast<unsigned>(c.classification)<static_cast<unsigned>(schema->classification)))
   return EventResult::Failure(EventStatus::ValidationFailed,"Event does not satisfy its registered schema");
  if(c.eventType.empty())return EventResult::Failure(EventStatus::Rejected,"Distributed event type is empty");std::vector<std::string>routeFields;if(schema)for(const auto&field:schema->fields)routeFields.push_back(field.name);auto routeDecision=state_->router.Explain(std::type_index(typeid(T)),c,true,routeFields,true);if(!routeDecision.allowed)return EventResult::Failure(EventStatus::Rejected,routeDecision.reason);
  if(!c.Validate(error,state_->config.requireSource))return EventResult::Failure(EventStatus::ValidationFailed,error);
  if(state_->config.accessController){
   if(!state_->config.accessController->Authenticate(principal,error))return EventResult::Failure(EventStatus::Unauthorized,error);if(state_->config.requireAuthenticatedProducer&&!principal.authenticated)return EventResult::Failure(EventStatus::Unauthorized,"Producer identity is not authenticated");
   EventAuthorizationRequest request;request.operation=EventOperation::Publish;request.principal=principal;request.eventType=c.eventType;request.channel=c.channel;if(schema)request.schemaOwner=schema->owner;request.context=c;
   if(!state_->config.accessController->Authorize(request,error))return EventResult::Failure(EventStatus::Unauthorized,error);
  }else if(state_->config.requireAuthenticatedProducer)return EventResult::Failure(EventStatus::Unauthorized,"Distributed publishing requires authenticated producer identity");
  if(state_->config.validateSchemas&&!state_->schemas.Validate(event,c.schemaVersion,error))return EventResult::Failure(EventStatus::ValidationFailed,error);
  OutboxEvent item;item.id=c.id;item.type=c.eventType;item.source=c.source;item.producerId=c.producerId;item.tenantId=c.tenantId;item.workspaceId=c.workspaceId;item.projectId=c.projectId;item.channel=c.channel;
  item.partitionKey=c.partitionKey;item.destinationPeer=std::string(peer);item.destinationTopic=std::string(topic);item.idempotencyKey=c.idempotencyKey;item.traceIdHex=c.traceIdHex;item.spanId=c.spanId;item.parentSpanId=c.parentSpanId;
  item.schemaVersion=c.schemaVersion;item.correlationId=c.correlationId;item.causationId=c.causationId.value;item.sequence=c.sequence;
  item.createdAtUnixMs=std::chrono::duration_cast<std::chrono::milliseconds>(c.createdAt.time_since_epoch()).count();
  item.publishedAtUnixMs=std::chrono::duration_cast<std::chrono::milliseconds>(c.publishedAtUtc.time_since_epoch()).count();
  item.traceFlags=c.traceFlags;item.priority=c.priority;item.classification=static_cast<std::uint8_t>(c.classification);if(schema&&!SetRetentionExpiry(&*schema,item.createdAtUnixMs,item.expiresAtUnixMs))return EventResult::Failure(EventStatus::ValidationFailed,"Schema retention expiry exceeds timestamp range");item.payload=payload;
  if(!retryPolicy.Valid()||ackTimeout.count()<=0)return EventResult::Failure(EventStatus::ValidationFailed,"Invalid distributed retry policy or ACK timeout");
  const auto beforeStorage=state_->middleware.Execute(EventMiddlewarePhase::BeforeStorage,c,[]{return EventResult{};});
  if(!beforeStorage.Accepted())return beforeStorage;
  bool inserted=false;
  if(!state_->metrics.Measure(EventLatencyKind::StorageFlush,[&]{return outbox.Append(std::move(item),&inserted);}))return EventResult::Failure(EventStatus::StorageFailed,"Outbox rejected a duplicate or conflicting durable distributed event");
  if(!inserted)return{EventStatus::Stored,0,"Event is already pending in the durable Outbox; the retry worker owns further delivery",c.sequence};
  const auto afterStorage=state_->middleware.Execute(EventMiddlewarePhase::AfterStorage,c,[]{return EventResult{};});
  if(!afterStorage.Accepted())return{EventStatus::Stored,0,"Event is durable; post-storage middleware rejected further processing: "+afterStorage.message,c.sequence};
  const auto now=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
  const auto delay=std::max<std::int64_t>(1,retryPolicy.DelayForJittered(1,c.id.value).count());
  const auto maxTimestamp=std::numeric_limits<std::int64_t>::max();
  if(ackTimeout.count()>maxTimestamp-now||delay>maxTimestamp-(now+ackTimeout.count()))return EventResult::Failure(EventStatus::ValidationFailed,"Distributed retry schedule exceeds timestamp range");
  if(!state_->metrics.Measure(EventLatencyKind::StorageFlush,[&]{return outbox.RecordAttempt(c.id,now,now+ackTimeout.count(),now+ackTimeout.count()+delay);}))
   return EventResult::Failure(EventStatus::StorageFailed,"Outbox could not persist the initial distributed attempt before transport send");
  auto sent=PublishDistributed(event,c,node,peer,topic,proof,serializer,error,std::move(principal));
  if(sent.status!=EventStatus::Accepted){
   if(!state_->metrics.Measure(EventLatencyKind::StorageFlush,[&]{return outbox.ScheduleRetry(c.id,now+delay,sent.message);}))return{EventStatus::Stored,0,"Event is durable; retry schedule update failed and the persisted ACK deadline remains active",c.sequence};
   return{EventStatus::Stored,0,"Event is durable; initial transport attempt failed and automatic retry is scheduled: "+sent.message,c.sequence};
  }
  return{EventStatus::Stored,0,"Persisted in Outbox; awaiting remote processing ACK and automatic retry timeout",c.sequence};
 }
 template<class T> requires std::default_initializable<T>
 EventDurableReplayReport ReplayDistributedOutbox(EventOutbox&outbox,Distributed::Node&node,std::string_view peer,
  std::string_view topic,std::span<const std::byte>proof,const EventSerializer<T>&serializer,std::string&error,EventPrincipal principal={}){
  EventDurableReplayReport report;const auto now=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();(void)outbox.Expire(now);auto pending=outbox.Pending();std::sort(pending.begin(),pending.end(),[](const OutboxEvent&a,const OutboxEvent&b){return a.sequence<b.sequence;});
  auto schema=state_->schemas.Find<T>();
  for(const auto&item:pending){++report.examined;if(item.destinationPeer!=peer||item.destinationTopic!=topic||!schema||item.type!=schema->name||!state_->schemas.Compatible<T>(item.schemaVersion,schema->version)){++report.remaining;continue;}
   ++report.matched;T event{};bool decoded=false;try{decoded=serializer.Decode(item.payload,event,error);}catch(...){decoded=false;}
   if(!decoded){++report.failed;++report.remaining;continue;}
   EventContext c;c.id=item.id;c.sequence=item.sequence;c.schemaVersion=item.schemaVersion;c.eventType=item.type;c.source=item.source;c.producerId=item.producerId;
   c.tenantId=item.tenantId;c.workspaceId=item.workspaceId;c.projectId=item.projectId;c.channel=item.channel;c.partitionKey=item.partitionKey;c.idempotencyKey=item.idempotencyKey;
   c.traceIdHex=item.traceIdHex;c.spanId=item.spanId;c.parentSpanId=item.parentSpanId;c.correlationId=item.correlationId;c.causationId={item.causationId};
   c.createdAt=std::chrono::system_clock::time_point{std::chrono::milliseconds{item.createdAtUnixMs}};
   c.publishedAtUtc=std::chrono::system_clock::time_point{std::chrono::milliseconds{item.publishedAtUnixMs}};
   c.traceFlags=item.traceFlags;c.priority=item.priority;c.classification=static_cast<DataClassification>(item.classification);
   auto sent=PublishDistributed(event,c,node,peer,topic,proof,serializer,error,principal);
   if(sent.status==EventStatus::Accepted)++report.remaining;else{++report.failed;++report.remaining;}
  }
  return report;
 }
 EventResult AcknowledgeDistributedOutbox(Distributed::Node&node,std::string_view peer,std::string_view topic,
  std::span<const std::byte>proof,EventOutbox&outbox,std::string_view expectedPeer,std::string_view expectedConsumer,std::string&error){
  EventLatencyRecorder ackLatency(state_->metrics,EventLatencyKind::Acknowledgement);const auto now=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();(void)outbox.Expire(now);std::vector<std::byte>body;Distributed::FrameHeader frameHeader;if(!node.Receive(peer,std::string(topic)+".ack",proof,body,error,&frameHeader)){state_->metrics.SetTransportHealth(false);return EventResult::Failure(EventStatus::TransportFailed,error.empty()?"ACK receive failed":error);}state_->metrics.SetTransportHealth(true);
  Distributed::ProcessingAcknowledgement ack;if(!Distributed::DecodeAcknowledgement(body,ack))return EventResult::Failure(EventStatus::ValidationFailed,"Malformed processing ACK");
  if(ack.peerId!=expectedPeer||ack.consumerId!=expectedConsumer)return EventResult::Failure(EventStatus::Unauthorized,"ACK identity mismatch");
  if(frameHeader.flags!=1||frameHeader.sequence!=ack.sequence)return EventResult::Failure(EventStatus::ValidationFailed,"ACK frame header does not match its acknowledgement payload");
  auto pending=outbox.Pending();auto found=std::find_if(pending.begin(),pending.end(),[&](const OutboxEvent&e){return e.id==ack.eventId&&e.sequence==ack.sequence&&e.partitionKey==ack.partitionKey&&e.destinationPeer==expectedPeer&&e.destinationTopic==topic;});
  if(found==pending.end())return EventResult::Failure(EventStatus::Rejected,"ACK does not match pending Outbox event");
  if(!state_->metrics.Measure(EventLatencyKind::StorageFlush,[&]{return outbox.Acknowledge(ack.eventId);}))return EventResult::Failure(EventStatus::StorageFailed,"ACK received but Outbox commit failed");
  WakeRetryWorker(state_,outbox);
  return{EventStatus::Delivered,1,"Remote processing acknowledged",ack.sequence};
 }
 bool QuarantineDistributedOutbox(EventOutbox&outbox,EventDeadLetterStore&deadLetters,EventId id,std::string reason,std::uint32_t attempts){
  const auto now=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();(void)outbox.Expire(now);auto pending=outbox.Pending();auto found=std::find_if(pending.begin(),pending.end(),[&](const OutboxEvent&e){return e.id==id;});if(found==pending.end())return false;
  DeadLetter letter;letter.id=found->id;letter.type=found->type;letter.reason=std::move(reason);letter.attempts=attempts;letter.payload=found->payload;
  if(!deadLetters.Put(std::move(letter)))return false;const bool acknowledged=state_->metrics.Measure(EventLatencyKind::StorageFlush,[&]{return outbox.Acknowledge(id);});if(acknowledged)WakeRetryWorker(state_,outbox);return acknowledged;
 }

 template<class T> requires std::default_initializable<T>
 EventResult ReceiveDistributed(
  Distributed::Node&node,std::string_view peer,std::string_view topic,std::span<const std::byte>proof,
  const EventSerializer<T>&serializer,std::string&error,EventPrincipal principal={},
  Distributed::PeerStateStore*peerState=nullptr,EventCheckpointStore*checkpointStore=nullptr,
  std::string consumerId={},std::string localPeerId={}){
  if(peerState&&(!checkpointStore||consumerId.empty()||localPeerId.empty()))return EventResult::Failure(EventStatus::ValidationFailed,"Reliable receive requires checkpoint store, consumer identity, and local peer identity");
  std::vector<std::byte>body;Distributed::FrameHeader receivedHeader;if(!node.Receive(peer,topic,proof,body,error,&receivedHeader))
    return EventResult::Failure(EventStatus::TransportFailed,error.empty()?"Distributed receive failed":error);
  Distributed::EventEnvelope envelope;if(!Distributed::DecodeEventEnvelope(body,envelope,64u*1024u*1024u))
    return EventResult::Failure(EventStatus::ValidationFailed,"Distributed event envelope is malformed");
  if((peerState?receivedHeader.flags!=2:(receivedHeader.flags!=0&&receivedHeader.flags!=2))||receivedHeader.sequence!=envelope.sequence)return EventResult::Failure(EventStatus::ValidationFailed,"Distributed event frame header does not match its envelope");
  auto current=state_->schemas.Find<T>();if(current&&(envelope.type!=current->name||
    !state_->schemas.Compatible<T>(envelope.schemaVersion,current->version)))
    return EventResult::Failure(EventStatus::SchemaIncompatible,"Distributed event schema is incompatible");
  if(peerState){
   const auto decision=peerState->Inspect(std::string(peer),envelope.partitionKey,consumerId,envelope.id,envelope.sequence);
   if(decision==Distributed::PeerEventDecision::Conflict||decision==Distributed::PeerEventDecision::Stale)
    return EventResult::Failure(EventStatus::Rejected,"Event conflicts with durable peer sequence state");
   if(decision==Distributed::PeerEventDecision::Duplicate){
    Distributed::ProcessingAcknowledgement ack{envelope.id,envelope.sequence,localPeerId,envelope.partitionKey,consumerId,Distributed::AcknowledgementKind::Duplicate};
    std::vector<std::byte>ackBody,ackFrame;Distributed::FrameHeader h;h.sequence=envelope.sequence;h.flags=1;
    if(!Distributed::EncodeAcknowledgement(ack,ackBody)||!Distributed::EncodeFrame(h,ackBody,ackFrame,64u*1024u*1024u)||!node.Send(peer,std::string(topic)+".ack",proof,ackFrame,error))
     return EventResult::Failure(EventStatus::TransportFailed,error.empty()?"Could not resend processing ACK":error);
    return{EventStatus::Delivered,0,"Duplicate already committed; ACK resent",envelope.sequence};
   }
  }
  auto schema=state_->schemas.Descriptor<T>(envelope.schemaVersion);
  if(state_->config.requireRegisteredSchemas&&!schema)return EventResult::Failure(EventStatus::ValidationFailed,"Distributed event schema is not registered");
  T event{};bool decoded=false;try{decoded=serializer.Decode(envelope.payload,event,error);}catch(...){decoded=false;}
  if(!decoded)return EventResult::Failure(EventStatus::ValidationFailed,error.empty()?"Distributed event payload could not be decoded":error);
  EventContext c;c.id=envelope.id;c.sequence=envelope.sequence;c.schemaVersion=envelope.schemaVersion;
  c.eventType=envelope.type;c.source=envelope.source;c.producerId=envelope.producerId;c.tenantId=envelope.tenantId;
  c.workspaceId=envelope.workspaceId;c.projectId=envelope.projectId;c.channel=envelope.channel;c.partitionKey=envelope.partitionKey;
  c.idempotencyKey=envelope.idempotencyKey;c.traceIdHex=envelope.traceIdHex;c.spanId=envelope.spanId;
  c.parentSpanId=envelope.parentSpanId;c.correlationId=envelope.correlationId;c.causationId={envelope.causationId};
  c.createdAt=std::chrono::system_clock::time_point{std::chrono::milliseconds{envelope.createdAtUnixMs}};
  c.publishedAtUtc=std::chrono::system_clock::time_point{std::chrono::milliseconds{envelope.publishedAtUnixMs}};
  c.traceFlags=envelope.traceFlags;c.priority=envelope.priority;c.classification=static_cast<DataClassification>(envelope.classification);c.MarkPublished();
  std::vector<std::string>routeFields;if(schema)for(const auto&field:schema->fields)routeFields.push_back(field.name);const auto route=state_->router.Explain(std::type_index(typeid(T)),c,true,routeFields,true);if(!route.allowed)return EventResult::Failure(EventStatus::Rejected,route.reason);
  auto result=Dispatch<T>(state_,event,c,std::move(principal),false);
  if(peerState&&result.status==EventStatus::Delivered){
   if(!checkpointStore->Commit(consumerId,envelope.sequence))return EventResult::Failure(EventStatus::StorageFailed,"Callback ran but checkpoint commit failed; retry requires idempotency");
   if(!peerState->CommitProcessed(std::string(peer),envelope.partitionKey,consumerId,envelope.id,envelope.sequence))return EventResult::Failure(EventStatus::StorageFailed,"Checkpoint committed but peer state commit failed");
   Distributed::ProcessingAcknowledgement ack{envelope.id,envelope.sequence,localPeerId,envelope.partitionKey,consumerId,Distributed::AcknowledgementKind::Processed};
   std::vector<std::byte>ackBody,ackFrame;Distributed::FrameHeader h;h.sequence=envelope.sequence;h.flags=1;
   if(!Distributed::EncodeAcknowledgement(ack,ackBody)||!Distributed::EncodeFrame(h,ackBody,ackFrame,64u*1024u*1024u)||!node.Send(peer,std::string(topic)+".ack",proof,ackFrame,error))
    return EventResult::Failure(EventStatus::TransportFailed,error.empty()?"Committed event but ACK send failed":error);
  }
  return result;
 }
 template<class T>EventDurableReceipt PublishDurableAsync(
  T event,EventContext c,EventOutbox&outbox,const EventSerializer<T>&serializer,
  EventDeliveryExecutor&executor,EventRetryPolicy policy,
  std::function<void(const EventResult&,std::uint32_t)> completion={},EventPrincipal principal={}){
  if(state_->stopping.load(std::memory_order_acquire)||!policy.Valid())return{};
  if(!c.sequence)c.sequence=c.id.value;c.MarkPublished();
  auto schema=state_->schemas.Descriptor<T>(c.schemaVersion);if((static_cast<unsigned>(c.classification)>=static_cast<unsigned>(DataClassification::Confidential)||(schema&&static_cast<unsigned>(schema->classification)>=static_cast<unsigned>(DataClassification::Confidential)))&&!state_->config.accessController)return{};
  if(static_cast<unsigned>(c.classification)>=static_cast<unsigned>(DataClassification::Confidential)&&!schema)return{};
  if(state_->config.requireRegisteredSchemas&&!schema)return{};
  if(schema){if(c.eventType.empty())c.eventType=schema->name;if(c.MetadataBytes()>schema->maxContextBytes)return{};if(c.eventType!=schema->name)return{};}
  if(c.eventType.empty())return{};std::vector<std::string>routeFields;if(schema)for(const auto&field:schema->fields)routeFields.push_back(field.name);if(!state_->router.Explain(std::type_index(typeid(T)),c,static_cast<unsigned>(c.classification)>=static_cast<unsigned>(DataClassification::Confidential),routeFields,true).allowed)return{};
  std::string error;if(!c.Validate(error,state_->config.requireSource))return{};
  if(state_->config.accessController){
    if(!state_->config.accessController->Authenticate(principal,error))return{};if(state_->config.requireAuthenticatedProducer&&!principal.authenticated)return{};
    EventAuthorizationRequest request;request.operation=EventOperation::Publish;request.principal=principal;
    request.eventType=c.eventType;request.channel=c.channel;if(schema)request.schemaOwner=schema->owner;request.context=c;
    if(!state_->config.accessController->Authorize(request,error))return{};
  }else if(state_->config.requireAuthenticatedProducer)return{};
  std::vector<std::byte>bytes;
  try{if(!serializer.Encode(event,bytes,error))return{};}catch(...){return{};}
  if(schema&&(bytes.size()>schema->maxPayloadBytes||c.MetadataBytes()>schema->maxContextBytes||
      static_cast<unsigned>(c.classification)<static_cast<unsigned>(schema->classification)))return{};
  if(state_->config.validateSchemas){try{if(!state_->schemas.Validate(event,c.schemaVersion,error))return{};}catch(...){return{};}}
  OutboxEvent item;item.id=c.id;item.type=c.eventType;item.source=c.source;item.producerId=c.producerId;
  item.tenantId=c.tenantId;item.workspaceId=c.workspaceId;item.projectId=c.projectId;item.channel=c.channel;item.partitionKey=c.partitionKey;
  item.idempotencyKey=c.idempotencyKey;item.traceIdHex=c.traceIdHex;item.spanId=c.spanId;item.parentSpanId=c.parentSpanId;
  item.schemaVersion=c.schemaVersion;item.correlationId=c.correlationId;item.causationId=c.causationId.value;
  item.sequence=c.sequence;item.createdAtUnixMs=std::chrono::duration_cast<std::chrono::milliseconds>(c.createdAt.time_since_epoch()).count();
  item.publishedAtUnixMs=std::chrono::duration_cast<std::chrono::milliseconds>(c.publishedAtUtc.time_since_epoch()).count();
  item.traceFlags=c.traceFlags;item.priority=c.priority;item.classification=static_cast<std::uint8_t>(c.classification);if(schema&&!SetRetentionExpiry(&*schema,item.createdAtUnixMs,item.expiresAtUnixMs))return{};item.payload=bytes;
  const auto beforeStorage=state_->middleware.Execute(EventMiddlewarePhase::BeforeStorage,c,[]{return EventResult{};});
  if(!beforeStorage.Accepted())return{};
  if(!state_->metrics.Measure(EventLatencyKind::StorageFlush,[&]{return outbox.Append(std::move(item));}))return{};
  const auto afterStorage=state_->middleware.Execute(EventMiddlewarePhase::AfterStorage,c,[]{return EventResult{};});
  if(!afterStorage.Accepted())return{c.id,true,EventResult{EventStatus::Stored,0,"Event is durable; post-storage middleware rejected further processing: "+afterStorage.message,c.sequence}};
  auto payload=std::make_shared<T>(std::move(event));auto delivered=std::make_shared<std::atomic_bool>(false);
  const auto id=c.id;const auto type=c.eventType;auto state=state_;
  auto receipt=executor.Submit(id,type,[state,payload,c,principal,&outbox,delivered](){
    if(delivered->load(std::memory_order_acquire)){
      if(state->metrics.Measure(EventLatencyKind::StorageFlush,[&]{return outbox.Acknowledge(c.id);}))return EventResult{EventStatus::Delivered,1,"delivery acknowledged after retry",c.sequence};
      return EventResult::Failure(EventStatus::StorageFailed,"Delivery succeeded but durable acknowledgement is still pending");
    }
    auto result=Dispatch<T>(state,*payload,c,principal,false,true,false);
    if(result.status==EventStatus::Delivered){
      delivered->store(true,std::memory_order_release);
      if(state->metrics.Measure(EventLatencyKind::StorageFlush,[&]{return outbox.Acknowledge(c.id);}))return result;
      return EventResult::Failure(EventStatus::StorageFailed,"Delivery succeeded but outbox acknowledgement failed");
    }
    if(result.status==EventStatus::NoSubscribers||result.status==EventStatus::SchemaIncompatible)
      return EventResult::Failure(EventStatus::ListenerFailed,"No compatible subscriber is currently available");
    return result;
  },policy,std::move(completion),std::move(bytes));
  return{id,true,receipt};
 }

 template<class T> requires std::default_initializable<T>
 EventDurableReplayReport ReplayDurable(
  EventOutbox&outbox,const EventSerializer<T>&serializer,EventPrincipal principal={}){
  EventDurableReplayReport report;auto current=state_->schemas.Find<T>();
  const auto now=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();(void)outbox.Expire(now);for(const auto&item:outbox.Pending()){
    ++report.examined;if(!current||item.type!=current->name||
      !state_->schemas.Compatible<T>(item.schemaVersion,current->version)){++report.remaining;continue;}
    ++report.matched;T event{};std::string error;bool decoded=false;
    try{decoded=serializer.Decode(item.payload,event,error);}catch(...){decoded=false;}
    if(!decoded){++report.failed;++report.remaining;continue;}
    EventContext c;c.id=item.id;c.sequence=item.sequence;c.schemaVersion=item.schemaVersion;
    c.eventType=item.type;c.source=item.source;c.producerId=item.producerId;c.channel=item.channel;
    c.tenantId=item.tenantId;c.workspaceId=item.workspaceId;c.projectId=item.projectId;c.partitionKey=item.partitionKey;
    c.idempotencyKey=item.idempotencyKey;c.traceIdHex=item.traceIdHex;c.spanId=item.spanId;
    c.parentSpanId=item.parentSpanId;c.correlationId=item.correlationId;c.causationId={item.causationId};
    c.createdAt=std::chrono::system_clock::time_point{std::chrono::milliseconds{item.createdAtUnixMs}};
    c.publishedAtUtc=std::chrono::system_clock::time_point{std::chrono::milliseconds{item.publishedAtUnixMs}};
    c.traceFlags=item.traceFlags;c.priority=item.priority;c.classification=static_cast<DataClassification>(item.classification);c.MarkPublished();
    auto result=Dispatch<T>(state_,event,c,principal,false);
    if(result.status==EventStatus::Delivered){
      if(state_->metrics.Measure(EventLatencyKind::StorageFlush,[&]{return outbox.Acknowledge(item.id);}))++report.delivered;
      else{++report.failed;++report.remaining;}
    }else{++report.failed;++report.remaining;}
  }
  return report;
 }
 EventMiddlewarePipeline& Middleware()noexcept{return state_->middleware;}EventSchemaRegistry& Schemas()noexcept{return state_->schemas;}EventRouter& Router()noexcept{return state_->router;}
 void ExportMetrics(EventMetricsExporter& exporter)const{exporter.Export(Metrics());}EventMetricsSnapshot Metrics()const noexcept{const auto q=state_->queue.Metrics();state_->metrics.SetGauges(q.depth,state_->activeDispatches.load(),state_->pendingTasks.load(),q.oldestEventAgeMicros);auto s=state_->metrics.Snapshot();s.enqueueToDispatch=q.enqueueToDispatch;s.latency[static_cast<std::size_t>(EventLatencyKind::EnqueueToDispatch)]=q.enqueueToDispatch;const auto merge=[](EventLatencyHistogramSnapshot&to,const EventLatencyHistogramSnapshot&from){to.count+=from.count;to.sumMicros+=from.sumMicros;to.maxMicros=std::max(to.maxMicros,from.maxMicros);for(std::size_t i=0;i<to.buckets.size();++i)to.buckets[i]+=from.buckets[i];};{std::scoped_lock lock(state_->retryWorkersMutex);for(const auto&entry:state_->retryWorkers)if(entry.second){const auto retry=entry.second->Snapshot();merge(s.latency[static_cast<std::size_t>(EventLatencyKind::RetryAttempt)],retry.retryLatency);merge(s.latency[static_cast<std::size_t>(EventLatencyKind::StorageFlush)],retry.storageLatency);s.retryWorkerRunning=s.retryWorkerRunning||retry.running;s.storageHealthy=s.storageHealthy&&retry.storageHealthy;s.transportHealthy=s.transportHealthy&&retry.transportHealthy;}}return s;}std::vector<EventHistoryRecord> History(const EventHistoryFilter&f={})const{return state_->history.Query(f);}
 EventConsumerMetricsSnapshot ConsumerMetrics(std::string_view consumerId,std::string_view tenantId={},std::string_view workspaceId={},std::string_view projectId={})const{
  if(consumerId.empty())return{};EventSubscriptionOptions identity;identity.consumerId=std::string(consumerId);identity.tenantId=std::string(tenantId);identity.workspaceId=std::string(workspaceId);identity.projectId=std::string(projectId);
  std::shared_ptr<ConsumerBudget>budget;{std::scoped_lock lock(state_->mutex);auto i=state_->consumerBudgets.find(ConsumerBudgetKey(identity));if(i==state_->consumerBudgets.end())return{};budget=i->second.lock();}
  if(!budget)return{};std::scoped_lock lock(*budget->gate);const auto asyncPending=budget->asyncQueued>budget->asyncInFlight?budget->asyncQueued-budget->asyncInFlight:0;return{budget->inFlight,budget->waiting.size()+asyncPending,budget->delivered.load(),budget->failed.load(),budget->admissionRejected.load(),budget->slowCallbacks.load()};
 }
 EventBusSnapshot Snapshot()const{EventBusSnapshot x;x.state=state_->lifecycle.load();x.metrics=Metrics();x.queueMetrics=state_->queue.Metrics();x.queued=x.queueMetrics.depth;x.workers=state_->configuredWorkers;x.historyRecords=state_->history.Size();std::scoped_lock lock(state_->mutex);for(const auto&[t,v]:state_->slots){(void)t;for(const auto&s:v)if(s->active->load())++x.subscriptions;}return x;}
 EventShutdownStatus ShutdownForStatus(std::chrono::milliseconds timeout,bool drain=true)noexcept{
  if(timeout.count()<0)return EventShutdownStatus::InvalidTimeout;
  const auto started=std::chrono::steady_clock::now();
  const auto maxTimeout=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::time_point::max()-started);
  const auto deadline=timeout==std::chrono::milliseconds::max()||timeout>=maxTimeout?std::chrono::steady_clock::time_point::max():started+timeout;
  std::unique_lock<std::timed_mutex> shutdown(state_->shutdownMutex,std::defer_lock);
  if(deadline==std::chrono::steady_clock::time_point::max())shutdown.lock();
  else if(!shutdown.try_lock_until(deadline))return EventShutdownStatus::TimedOut;
  if(state_->lifecycleCoordinator.BeginStopping()){
   const auto cancelled=state_->queue.Close(drain);
   if(cancelled){state_->pendingTasks-=cancelled;state_->metrics.Cancelled(cancelled);NotifyDrained(state_);}
  }
  if(dispatchDepth_>0){RequestStopRetryWorkers(state_);return EventShutdownStatus::ReentrantCall;}
  if(!StopRetryWorkersUntil(state_,deadline))return EventShutdownStatus::TimedOut;
  std::unique_lock lock(state_->drainMutex);
  const auto done=[&]{return state_->pendingTasks.load(std::memory_order_acquire)==0&&state_->activeDispatches.load(std::memory_order_acquire)==0&&state_->workersExited.load(std::memory_order_acquire)>=state_->workers.size();};
  bool ready=false;
  if(deadline==std::chrono::steady_clock::time_point::max()){state_->drained.wait(lock,done);ready=true;}
  else ready=state_->drained.wait_until(lock,deadline,done);
  if(!ready)return EventShutdownStatus::TimedOut;
  lock.unlock();
  for(auto&w:state_->workers)if(w.joinable())w.join();
  state_->workers.clear();Deactivate(state_);state_->lifecycle=EventBusState::Stopped;return EventShutdownStatus::Stopped;
 }
 bool ShutdownFor(std::chrono::milliseconds timeout,bool drain=true)noexcept{return ShutdownForStatus(timeout,drain)==EventShutdownStatus::Stopped;}
 void Shutdown(bool drain=true)noexcept{(void)ShutdownFor(std::chrono::milliseconds::max(),drain);}
private:
 struct ThreadJoinReaper final{
  std::mutex mutex;std::condition_variable ready;std::deque<std::thread> pending;bool stopping=false;std::thread runner;
  ThreadJoinReaper():runner([this]{for(;;){std::thread next;{std::unique_lock lock(mutex);ready.wait(lock,[&]{return stopping||!pending.empty();});if(pending.empty()&&stopping)break;next=std::move(pending.front());pending.pop_front();}if(next.joinable())next.join();}}){}
  ~ThreadJoinReaper(){{std::scoped_lock lock(mutex);stopping=true;}ready.notify_all();if(runner.joinable())runner.join();}
  void Submit(std::thread worker){if(!worker.joinable())return;{std::scoped_lock lock(mutex);pending.push_back(std::move(worker));}ready.notify_one();}
 };
 static void SubmitThreadForJoin(std::thread worker){static ThreadJoinReaper reaper;reaper.Submit(std::move(worker));}
 static bool SetRetentionExpiry(const EventSchemaDescriptor*schema,std::int64_t created,std::int64_t&expiry)noexcept{
  expiry=0;if(!schema||schema->deletionPolicy!=EventDeletionPolicy::DeleteAfterRetention)return true;
  if(!schema->retentionDays||created<0)return false;
  std::uint32_t retentionDays=schema->retentionDays;for(const auto&field:schema->fields)if(field.retentionDays)retentionDays=std::min(retentionDays,field.retentionDays);
  constexpr std::uint64_t dayMs=86400000;const auto delta=static_cast<std::uint64_t>(retentionDays)*dayMs;
  if(delta>static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()-created))return false;
  expiry=created+static_cast<std::int64_t>(delta);return true;
 }
 template<class T,class F,class P>EventSubscription SubscribeImpl(F&&fn,EventSubscriptionOptions o,P filter){
  using L=std::decay_t<F>;static_assert(std::is_invocable_v<L&,const T&>||std::is_invocable_v<L&,const T&,const EventContext&>);if(!o.Valid())throw std::invalid_argument("Invalid subscription options");auto d=state_->schemas.Descriptor<T>(o.schemaVersion?o.schemaVersion:EventSchema<T>::Version);if(d&&static_cast<unsigned>(d->classification)>=static_cast<unsigned>(DataClassification::Confidential)&&!state_->config.accessController)throw std::invalid_argument("Confidential schemas require an access controller for owner and consumer authorization");if(d&&!state_->schemas.ConsumerAllowed<T>(d->version,o.consumerId))throw std::invalid_argument("Consumer is not allowed by the registered event schema");auto type=d?d->name:typeid(T).name();
  if(state_->config.accessController){std::string error;if(!state_->config.accessController->Authenticate(o.principal,error))throw std::runtime_error(error.empty()?"Subscriber authentication failed":error);if(state_->config.requireAuthenticatedSubscribers&&!o.principal.authenticated)throw std::runtime_error("Subscriber identity is not authenticated");EventAuthorizationRequest q;q.operation=EventOperation::Subscribe;q.principal=o.principal;q.eventType=type;q.channel=o.channel;if(d)q.schemaOwner=d->owner;q.context.eventType=type;q.context.channel=o.channel;q.context.source=o.source;q.context.schemaVersion=d?d->version:o.schemaVersion;q.context.classification=d?d->classification:DataClassification::Internal;q.context.tenantId=o.tenantId;q.context.workspaceId=o.workspaceId;q.context.projectId=o.projectId;if(!state_->config.accessController->Authorize(q,error))throw std::runtime_error(error.empty()?"Subscription is not authorized":error);}else if(state_->config.requireAuthenticatedSubscribers)throw std::runtime_error("Authenticated subscribers require an access controller");
  auto slot=std::make_shared<Slot>();slot->options=std::move(o);auto listener=std::make_shared<L>(std::forward<F>(fn));slot->callback=[listener](const void*p,const EventContext&context){if constexpr(std::is_invocable_v<L&,const T&,const EventContext&>)std::invoke(*listener,*static_cast<const T*>(p),context);else std::invoke(*listener,*static_cast<const T*>(p));};slot->filter=std::move(filter);
  {std::scoped_lock lock(state_->mutex);if(state_->stopping.load())throw std::runtime_error("Event bus is stopping");for(auto i=state_->slots.begin();i!=state_->slots.end();){auto&existing=i->second;std::erase_if(existing,[](const auto&old){std::scoped_lock g(*old->gate);return !old->active->load()&&old->inFlight==0;});if(existing.empty())i=state_->slots.erase(i);else ++i;}for(auto i=state_->consumerBudgets.begin();i!=state_->consumerBudgets.end();)if(i->second.expired())i=state_->consumerBudgets.erase(i);else ++i;
   if(slot->options.consumerId.empty()){slot->budget=std::make_shared<ConsumerBudget>();slot->budget->maxInFlight=slot->options.maxInFlight;slot->budget->maxAsyncInFlight=slot->options.maxAsyncInFlight;slot->budget->maxPendingDeliveries=slot->options.maxPendingDeliveries;}
   else{const auto key=ConsumerBudgetKey(slot->options);auto i=state_->consumerBudgets.find(key);if(i!=state_->consumerBudgets.end())slot->budget=i->second.lock();
    if(slot->budget&&(slot->budget->maxInFlight!=slot->options.maxInFlight||slot->budget->maxAsyncInFlight!=slot->options.maxAsyncInFlight||slot->budget->maxPendingDeliveries!=slot->options.maxPendingDeliveries))throw std::invalid_argument("All subscriptions for one consumer scope must use identical concurrency and pending-delivery quotas");
    if(!slot->budget){slot->budget=std::make_shared<ConsumerBudget>();slot->budget->maxInFlight=slot->options.maxInFlight;slot->budget->maxAsyncInFlight=slot->options.maxAsyncInFlight;slot->budget->maxPendingDeliveries=slot->options.maxPendingDeliveries;state_->consumerBudgets[key]=slot->budget;}}
   slot->gate=slot->budget->gate;auto&v=state_->slots[typeid(T)];std::erase_if(v,[](const auto&s){std::scoped_lock g(*s->gate);return !s->active->load()&&s->inFlight==0;});v.push_back(slot);}
  Audit(state_,{EventOperation::Subscribe,{},type,slot->options.principal.subject,{},slot->options.tenantId,slot->options.workspaceId,slot->options.channel,"accepted",{},std::chrono::system_clock::now(),d?d->classification:DataClassification::Internal});std::weak_ptr<Slot> weak=slot;
  return EventSubscription(slot->active,
   [weak](bool active){if(auto s=weak.lock()){std::scoped_lock g(*s->gate);s->active->store(active,std::memory_order_release);if(!active)s->paused.store(false,std::memory_order_release);s->idle.notify_all();if(s->budget)s->budget->idle.notify_all();}},
   [weak](bool paused){if(auto s=weak.lock()){std::scoped_lock g(*s->gate);if(s->active->load(std::memory_order_acquire)){s->paused.store(paused,std::memory_order_release);s->idle.notify_all();if(s->budget)s->budget->idle.notify_all();}}},
   [weak](std::chrono::milliseconds timeout){auto s=weak.lock();if(!s)return true;if(std::find(EventBusCore::callbackStack_.begin(),EventBus::callbackStack_.end(),s.get())!=EventBus::callbackStack_.end())return false;std::unique_lock<std::recursive_mutex>g(*s->gate);auto idle=[&]{return s->inFlight==0&&s->waiting.empty();};if(timeout==std::chrono::milliseconds::max()){s->idle.wait(g,idle);return true;}return s->idle.wait_for(g,timeout,idle);}
  );
 }
 static void RequestStopRetryWorkers(const std::shared_ptr<State>&s)noexcept{std::scoped_lock lock(s->retryWorkersMutex);for(auto&[outbox,worker]:s->retryWorkers){(void)outbox;if(worker)worker->RequestStop();}}
 static bool StopRetryWorkersUntil(const std::shared_ptr<State>&s,std::chrono::steady_clock::time_point deadline)noexcept{
  std::vector<std::shared_ptr<DistributedOutboxRetryWorker>> workers;
  {std::scoped_lock lock(s->retryWorkersMutex);for(auto&[outbox,worker]:s->retryWorkers){(void)outbox;if(worker)workers.push_back(worker);}}
  for(auto&worker:workers)worker->RequestStop();
  for(auto&worker:workers){
   std::chrono::milliseconds remaining=std::chrono::milliseconds::max();
   if(deadline!=std::chrono::steady_clock::time_point::max()){
    const auto now=std::chrono::steady_clock::now();if(now>=deadline)return false;
    const auto left=deadline-now;remaining=std::chrono::duration_cast<std::chrono::milliseconds>(left);
   }
   if(!worker->StopFor(remaining))return false;
  }
  {std::scoped_lock lock(s->retryWorkersMutex);s->retryWorkers.clear();}
  return true;
 }
 static void WakeRetryWorker(const std::shared_ptr<State>&s,EventOutbox&outbox)noexcept{std::shared_ptr<DistributedOutboxRetryWorker> worker;{std::scoped_lock lock(s->retryWorkersMutex);auto i=s->retryWorkers.find(&outbox);if(i!=s->retryWorkers.end())worker=i->second;}if(worker)worker->Wake();}
 static std::string ConsumerBudgetKey(const EventSubscriptionOptions&o){std::string key;const auto append=[&](const std::string&v){key+=std::to_string(v.size());key.push_back(':');key+=v;};append(o.consumerId);append(o.tenantId);append(o.workspaceId);append(o.projectId);return key;}
 static bool Matches(const EventSubscriptionOptions&o,const EventContext&c){return o.Matches(c);}
 static void Audit(const std::shared_ptr<State>&s,EventAuditRecord r)noexcept{if(!s->config.auditSink)return;if(r.reason.size()>4096)r.reason.resize(4096);const auto classification=static_cast<unsigned>(r.classification);if(classification>=static_cast<unsigned>(DataClassification::Confidential)){r.source.clear();r.subject.clear();r.reason="redacted by event classification policy";}if(classification>=static_cast<unsigned>(DataClassification::Restricted)){r.tenantId.clear();r.workspaceId.clear();r.channel.clear();}s->config.auditSink->Record(r);}
 static void NotifyDrained(const std::shared_ptr<State>&s)noexcept{{std::scoped_lock lock(s->drainMutex);}s->drained.notify_all();}
 static void Deactivate(const std::shared_ptr<State>&s)noexcept{std::vector<std::shared_ptr<Slot>> all;{std::scoped_lock lock(s->mutex);for(auto&[t,v]:s->slots){(void)t;all.insert(all.end(),v.begin(),v.end());}s->slots.clear();}for(auto&x:all){std::scoped_lock g(*x->gate);x->active->store(false);x->paused.store(false);x->idle.notify_all();if(x->budget)x->budget->idle.notify_all();}}
 template<class T>static EventResult Dispatch(const std::shared_ptr<State>&s,const T&e,const EventContext&original,EventPrincipal p,bool duringDrain,bool producerAuthenticated=false,bool producerAuthorized=false,bool preRejectedConsumer=false,const std::vector<std::shared_ptr<Slot>>*selectedSlots=nullptr){
  s->activeDispatches++;DispatchGuard guard(s);DispatchDepthGuard depth;EventContext c=original;if(s->stopping.load()&&!duringDrain)return EventResult::Failure(EventStatus::Stopped,"Event bus is stopped");
  auto routeDecision=s->router.Explain(std::type_index(typeid(T)),c,static_cast<unsigned>(c.classification)>=static_cast<unsigned>(DataClassification::Confidential));if(!routeDecision.allowed){s->metrics.Rejected();return EventResult::Failure(EventStatus::Rejected,routeDecision.reason);}
  if(p.subject.empty())p.subject=c.producerId;auto schema=s->schemas.Descriptor<T>(c.schemaVersion);if(c.eventType.empty()&&schema)c.eventType=schema->name;std::string error;if(!c.Validate(error,s->config.requireSource)){s->metrics.Rejected();auto r=EventResult::Failure(EventStatus::ValidationFailed,error);s->history.Append({c,r.status,0,r.message});Audit(s,{EventOperation::Publish,c.id,c.eventType,p.subject,c.source,c.tenantId,c.workspaceId,c.channel,"rejected",r.message,std::chrono::system_clock::now(),c.classification});return r;}
  if(s->config.accessController){if(!producerAuthenticated&&!s->config.accessController->Authenticate(p,error)){s->metrics.Rejected();auto r=EventResult::Failure(EventStatus::Unauthorized,error.empty()?"Producer authentication failed":error);s->history.Append({c,r.status,0,r.message});Audit(s,{EventOperation::Publish,c.id,c.eventType,p.subject,c.source,c.tenantId,c.workspaceId,c.channel,"denied",r.message,std::chrono::system_clock::now(),c.classification});return r;}}
  else if(s->config.requireAuthenticatedProducer){s->metrics.Rejected();return EventResult::Failure(EventStatus::Unauthorized,"Authenticated publishing requires an access controller");}
  if(s->config.requireAuthenticatedProducer&&!p.authenticated)return EventResult::Failure(EventStatus::Unauthorized,"Producer identity is not authenticated");
  if(static_cast<unsigned>(c.classification)>=static_cast<unsigned>(DataClassification::Confidential)&&!schema)return EventResult::Failure(EventStatus::ValidationFailed,"Confidential events require a registered schema and consumer policy");if(s->config.requireRegisteredSchemas&&!schema)return EventResult::Failure(EventStatus::ValidationFailed,"No registered event schema for this type and version");std::vector<std::string>routeFields;if(schema)for(const auto&field:schema->fields)routeFields.push_back(field.name);auto fieldRouteDecision=s->router.Explain(std::type_index(typeid(T)),c,static_cast<unsigned>(c.classification)>=static_cast<unsigned>(DataClassification::Confidential),routeFields,true);if(!fieldRouteDecision.allowed){s->metrics.Rejected();return EventResult::Failure(EventStatus::Rejected,fieldRouteDecision.reason);}
  if(schema&&c.MetadataBytes()>schema->maxContextBytes)return EventResult::Failure(EventStatus::ValidationFailed,"Event context exceeds registered schema metadata budget");if(c.eventType.empty())c.eventType=schema?schema->name:typeid(T).name();if(schema&&c.eventType!=schema->name)return EventResult::Failure(EventStatus::ValidationFailed,"Event type does not match its registered schema owner contract");
  if(schema&&static_cast<unsigned>(c.classification)<static_cast<unsigned>(schema->classification))return EventResult::Failure(EventStatus::Unauthorized,"Event classification is below the registered schema policy");if((static_cast<unsigned>(c.classification)>=static_cast<unsigned>(DataClassification::Confidential)||(schema&&static_cast<unsigned>(schema->classification)>=static_cast<unsigned>(DataClassification::Confidential)))&&!s->config.accessController)return EventResult::Failure(EventStatus::Unauthorized,"Confidential/restricted events require an access controller");
  if(s->config.accessController&&!producerAuthorized){EventAuthorizationRequest q;q.operation=EventOperation::Publish;q.principal=p;q.eventType=c.eventType;q.channel=c.channel;if(schema)q.schemaOwner=schema->owner;q.context=c;if(!s->config.accessController->Authorize(q,error)){s->metrics.Rejected();auto r=EventResult::Failure(EventStatus::Unauthorized,error.empty()?"Producer is not authorized":error);s->history.Append({c,r.status,0,r.message});Audit(s,{EventOperation::Publish,c.id,c.eventType,p.subject,c.source,c.tenantId,c.workspaceId,c.channel,"denied",r.message,std::chrono::system_clock::now(),c.classification});return r;}}
  if(s->config.validateSchemas){try{if(!s->schemas.Validate(e,c.schemaVersion,error)){s->metrics.Rejected();auto r=EventResult::Failure(EventStatus::ValidationFailed,error);s->history.Append({c,r.status,0,r.message});return r;}}catch(const std::exception&x){return EventResult::Failure(EventStatus::ValidationFailed,x.what());}catch(...){return EventResult::Failure(EventStatus::ValidationFailed,"Schema validator threw an unknown exception");}}
  // Async publication supplies the immutable subscription set captured at enqueue time.
  // Synchronous publication has no preselected set and snapshots the registry here.
  std::vector<std::shared_ptr<Slot>> slots;
  if(selectedSlots){
   slots=*selectedSlots;
  }else{
   std::scoped_lock lock(s->mutex);
   auto i=s->slots.find(typeid(T));
   if(i!=s->slots.end())slots=i->second;
  }
  std::stable_sort(slots.begin(),slots.end(),[](const auto&a,const auto&b){return a->options.priority<b->options.priority;});
  const auto terminal=[&](){EventResult r{EventStatus::NoSubscribers,0,{}};bool failed=false,denied=false,incompatible=false,admissionRejected=preRejectedConsumer;std::vector<const ConsumerBudget*>rejectedConsumers;
   for(const auto&slot:slots){if(!Matches(slot->options,c))continue;auto policy=s->schemas.Descriptor<T>(c.schemaVersion);if(policy&&!s->schemas.ConsumerAllowed<T>(c.schemaVersion,slot->options.consumerId)){denied=true;Audit(s,{EventOperation::Deliver,c.id,c.eventType,slot->options.principal.subject,c.source,c.tenantId,c.workspaceId,c.channel,"denied","consumer is not allowed by event schema",std::chrono::system_clock::now(),c.classification});continue;}if(policy){std::vector<std::string>fieldNames;fieldNames.reserve(policy->fields.size());for(const auto&field:policy->fields)fieldNames.push_back(field.name);auto fieldDecision=s->router.Explain(std::type_index(typeid(T)),c,false,fieldNames,true);if(!fieldDecision.allowed){denied=true;Audit(s,{EventOperation::Deliver,c.id,c.eventType,slot->options.principal.subject,c.source,c.tenantId,c.workspaceId,c.channel,"denied",fieldDecision.reason,std::chrono::system_clock::now(),c.classification});continue;}}if(slot->options.schemaVersion&&!s->schemas.Compatible<T>(c.schemaVersion,slot->options.schemaVersion)){incompatible=true;continue;}
    if(s->config.accessController){EventAuthorizationRequest q;q.operation=EventOperation::Deliver;q.principal=slot->options.principal;q.eventType=c.eventType;q.channel=c.channel;if(policy)q.schemaOwner=policy->owner;q.context=c;std::string why;if(!s->config.accessController->Authorize(q,why)){denied=true;Audit(s,{EventOperation::Deliver,c.id,c.eventType,slot->options.principal.subject,c.source,c.tenantId,c.workspaceId,c.channel,"denied",why,std::chrono::system_clock::now(),c.classification});continue;}}
    bool admitted=false;{
     std::unique_lock<std::recursive_mutex>g(*slot->gate);
     auto&budget=*slot->budget;
     const auto canEnter=[&](std::uint64_t ticket,std::uint64_t consumerTicket){return !slot->active->load(std::memory_order_acquire)||slot->paused.load(std::memory_order_acquire)||(!slot->paused.load(std::memory_order_acquire)&&slot->inFlight<slot->options.maxInFlight&&budget.inFlight<budget.maxInFlight&&(!duringDrain||budget.asyncInFlight<budget.maxAsyncInFlight)&&(duringDrain||budget.asyncQueued==budget.asyncInFlight)&&!slot->waiting.empty()&&slot->waiting.front()==ticket&&!budget.waiting.empty()&&budget.waiting.front()==consumerTicket);};
     if(slot->active->load(std::memory_order_acquire)&&!slot->paused.load(std::memory_order_acquire)&&slot->inFlight<slot->options.maxInFlight&&budget.inFlight<budget.maxInFlight&&(!duringDrain||budget.asyncInFlight<budget.maxAsyncInFlight)&&(duringDrain||budget.asyncQueued==budget.asyncInFlight)&&slot->waiting.empty()&&budget.waiting.empty()){
      if(slot->options.once){slot->active->store(false,std::memory_order_release);slot->idle.notify_all();budget.idle.notify_all();}
      ++slot->inFlight;++budget.inFlight;if(duringDrain)++budget.asyncInFlight;admitted=true;
     }else if(!duringDrain&&slot->active->load(std::memory_order_acquire)&&slot->options.maxPendingDeliveries&&slot->waiting.size()<slot->options.maxPendingDeliveries&&budget.maxPendingDeliveries&&budget.waiting.size()+budget.asyncQueued<budget.maxPendingDeliveries){
      const auto ticket=slot->nextAdmissionTicket++;const auto consumerTicket=budget.nextAdmissionTicket++;slot->waiting.push_back(ticket);budget.waiting.push_back(consumerTicket);
      bool ready=false;
      if(slot->options.admissionTimeout==std::chrono::milliseconds::max()){budget.idle.wait(g,[&]{return canEnter(ticket,consumerTicket);});ready=true;}
      else if(slot->options.admissionTimeout.count()>0)ready=budget.idle.wait_for(g,slot->options.admissionTimeout,[&]{return canEnter(ticket,consumerTicket);});
      if(ready&&slot->active->load(std::memory_order_acquire)&&!slot->paused.load(std::memory_order_acquire)&&slot->inFlight<slot->options.maxInFlight&&budget.inFlight<budget.maxInFlight&&!slot->waiting.empty()&&slot->waiting.front()==ticket&&!budget.waiting.empty()&&budget.waiting.front()==consumerTicket){
       slot->waiting.pop_front();budget.waiting.pop_front();if(slot->options.once){slot->active->store(false,std::memory_order_release);slot->idle.notify_all();budget.idle.notify_all();}++slot->inFlight;++budget.inFlight;admitted=true;slot->idle.notify_all();budget.idle.notify_all();
      }else{auto queued=std::find(slot->waiting.begin(),slot->waiting.end(),ticket);if(queued!=slot->waiting.end())slot->waiting.erase(queued);auto consumerQueued=std::find(budget.waiting.begin(),budget.waiting.end(),consumerTicket);if(consumerQueued!=budget.waiting.end())budget.waiting.erase(consumerQueued);}
      slot->idle.notify_all();budget.idle.notify_all();
     }
    }if(!admitted){if(slot->active->load(std::memory_order_acquire)&&!slot->paused.load(std::memory_order_acquire)&&std::find(rejectedConsumers.begin(),rejectedConsumers.end(),slot->budget.get())==rejectedConsumers.end()){rejectedConsumers.push_back(slot->budget.get());slot->budget->admissionRejected.fetch_add(1,std::memory_order_relaxed);s->metrics.ConsumerAdmissionRejected();admissionRejected=true;}continue;}InFlightGuard in(slot,duringDrain);
    {const auto callbackStarted=std::chrono::steady_clock::now();bool callbackSucceeded=false,callbackFailed=false;CallbackDepthGuard cb;CallbackSlotGuard current(slot.get());
     for(std::uint32_t attempt=0;attempt<slot->options.retryPolicy.maxAttempts;++attempt){const auto attemptNumber=attempt+1;
      try{if(slot->filter(&e)){slot->callback(&e,c);callbackSucceeded=true;++r.delivered;slot->budget->delivered.fetch_add(1,std::memory_order_relaxed);}r.message.clear();break;}
      catch(const std::exception&x){slot->budget->failed.fetch_add(1,std::memory_order_relaxed);s->metrics.Failed();callbackFailed=attemptNumber==slot->options.retryPolicy.maxAttempts;r.message=x.what();}
      catch(...){slot->budget->failed.fetch_add(1,std::memory_order_relaxed);s->metrics.Failed();callbackFailed=attemptNumber==slot->options.retryPolicy.maxAttempts;r.message="Unknown listener/filter exception";}
      if(attemptNumber<slot->options.retryPolicy.maxAttempts){const auto delay=slot->options.retryPolicy.DelayForJittered(attemptNumber,c.id.value);if(delay.count()>0)std::this_thread::sleep_for(delay);}
      else failed=true;
     }
     s->metrics.ObserveLatency(EventLatencyKind::Callback,std::chrono::steady_clock::now()-callbackStarted);if(callbackSucceeded)s->metrics.RecordOutcome({slot->options.consumerId,c.eventType,c.tenantId},EventMetricOutcome::Delivered);else if(callbackFailed)s->metrics.RecordOutcome({slot->options.consumerId,c.eventType,c.tenantId},EventMetricOutcome::Failed);if(slot->options.slowCallbackThreshold.count()>0&&std::chrono::steady_clock::now()-callbackStarted>slot->options.slowCallbackThreshold){slot->budget->slowCallbacks.fetch_add(1,std::memory_order_relaxed);s->metrics.SlowCallback();}}
   }
   r.status=failed?EventStatus::ListenerFailed:(admissionRejected?EventStatus::ConsumerOverloaded:(r.delivered?EventStatus::Delivered:(denied?EventStatus::Unauthorized:(incompatible?EventStatus::SchemaIncompatible:EventStatus::NoSubscribers))));if(admissionRejected&&!failed)r.message=r.delivered?"Some consumer scopes rejected admission; delivered count is partial":"Consumer admission quota reached";s->metrics.Delivered(r.delivered);
   {std::scoped_lock lock(s->mutex);auto i=s->slots.find(typeid(T));if(i!=s->slots.end()){std::erase_if(i->second,[](const auto&x){std::scoped_lock g(*x->gate);return !x->active->load()&&x->inFlight==0;});if(i->second.empty())s->slots.erase(i);}}
   return r;
  };
  s->metrics.Published();s->metrics.RecordOutcome({{},c.eventType,c.tenantId},EventMetricOutcome::Published);EventResult result;try{result=s->middleware.Execute(c,terminal);}catch(const std::exception&x){s->metrics.Failed();result=EventResult::Failure(EventStatus::MiddlewareRejected,x.what());}catch(...){s->metrics.Failed();result=EventResult::Failure(EventStatus::MiddlewareRejected,"Middleware threw an unknown exception");}
  s->history.Append({c,result.status,result.delivered,result.message});if(result.status==EventStatus::Delivered)s->metrics.RecordOutcome({{},c.eventType,c.tenantId},EventMetricOutcome::Delivered);else if(result.status==EventStatus::Rejected)s->metrics.RecordOutcome({{},c.eventType,c.tenantId},EventMetricOutcome::Rejected);else if(result.status==EventStatus::ListenerFailed||result.status==EventStatus::MiddlewareRejected||result.status==EventStatus::StorageFailed)s->metrics.RecordOutcome({{},c.eventType,c.tenantId},EventMetricOutcome::Failed);Audit(s,{EventOperation::Publish,c.id,c.eventType,p.subject,c.source,c.tenantId,c.workspaceId,c.channel,result.Accepted()?"delivered":"failed",result.message,std::chrono::system_clock::now(),c.classification});return result;
 }
 struct PendingGuard{std::shared_ptr<State>s;~PendingGuard(){s->pendingTasks--;NotifyDrained(s);}};
 struct DispatchGuard{std::shared_ptr<State>s;~DispatchGuard(){s->activeDispatches--;NotifyDrained(s);}};
 struct DispatchDepthGuard{DispatchDepthGuard(){++dispatchDepth_;}~DispatchDepthGuard(){--dispatchDepth_;}};
 struct CallbackDepthGuard{CallbackDepthGuard(){++dispatchDepth_;}~CallbackDepthGuard(){--dispatchDepth_;}};
 struct InFlightGuard{std::shared_ptr<Slot>s;bool asynchronous=false;InFlightGuard(std::shared_ptr<Slot>slot,bool async):s(std::move(slot)),asynchronous(async){}~InFlightGuard(){std::scoped_lock g(*s->gate);--s->inFlight;if(s->budget&&s->budget->inFlight)--s->budget->inFlight;if(asynchronous&&s->budget&&s->budget->asyncInFlight)--s->budget->asyncInFlight;s->idle.notify_all();if(s->budget)s->budget->idle.notify_all();}};
 struct CallbackSlotGuard{explicit CallbackSlotGuard(const Slot*s){callbackStack_.push_back(s);}~CallbackSlotGuard(){callbackStack_.pop_back();}};
 inline static thread_local std::size_t dispatchDepth_=0;inline static thread_local std::vector<const Slot*>callbackStack_;
 static void Worker(const std::shared_ptr<State>&s){
  s->dispatchEngine.RunWorker([&]{s->metrics.Failed();},[&]{s->workersExited.fetch_add(1,std::memory_order_acq_rel);NotifyDrained(s);});
 }
 std::shared_ptr<State> state_;
};
}
