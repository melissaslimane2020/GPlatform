#pragma once
#include "EventQueuePolicy.hpp"
#include "EventSecurity.hpp"
#include <chrono>
#include <cstddef>
#include <memory>
namespace GPlatform::Events {
struct EventBusConfig {
 EventQueuePolicy queue{};std::size_t workerCount=1;bool validateSchemas=true;
 std::chrono::milliseconds enqueueTimeout{250};std::size_t historyCapacity=4096;
 bool requireSource=false,requireAuthenticatedProducer=false,requireAuthenticatedSubscribers=false,requireRegisteredSchemas=false;
 std::shared_ptr<const EventAccessController> accessController;std::shared_ptr<EventAuditSink> auditSink;
 bool Valid()const noexcept{
  const bool queuePolicy=queue.overflow==QueueOverflow::RejectNewest||queue.overflow==QueueOverflow::DropOldest||queue.overflow==QueueOverflow::BlockProducer;
  const bool authPolicy=(!requireAuthenticatedProducer&&!requireAuthenticatedSubscribers)||static_cast<bool>(accessController);
  return queue.capacity>0&&workerCount>0&&enqueueTimeout.count()>=0&&historyCapacity>0&&queuePolicy&&authPolicy;
 }
};
}
