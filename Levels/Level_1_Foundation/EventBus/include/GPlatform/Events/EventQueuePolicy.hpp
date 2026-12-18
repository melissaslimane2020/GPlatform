#pragma once
#include <cstddef>
namespace GPlatform::Events {
enum class QueueOverflow { RejectNewest, DropOldest, BlockProducer };
struct EventQueuePolicy { std::size_t capacity=4096; QueueOverflow overflow=QueueOverflow::RejectNewest; };
}
