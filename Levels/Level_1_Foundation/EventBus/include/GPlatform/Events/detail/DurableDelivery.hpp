#pragma once
#include "../EventOutbox.hpp"
#include "../DistributedOutboxRetryWorker.hpp"
#include <memory>
#include <mutex>
#include <unordered_map>
namespace GPlatform::Events::Detail {
struct DurableDelivery {
 std::mutex mutex;
 std::unordered_map<EventOutbox*,std::shared_ptr<DistributedOutboxRetryWorker>> workers;
};
}
