#pragma once
#include "EventQueuePolicy.hpp"
#include <cstddef>
namespace GPlatform::Events {
struct EventBusConfig {
 EventQueuePolicy queue{};
 std::size_t workerCount=1;
 bool validateSchemas=true;
 bool Valid() const noexcept {
  return queue.capacity>0 && workerCount>0 &&
   (queue.overflow==QueueOverflow::RejectNewest || queue.overflow==QueueOverflow::DropOldest || queue.overflow==QueueOverflow::BlockProducer);
 }
};
}
