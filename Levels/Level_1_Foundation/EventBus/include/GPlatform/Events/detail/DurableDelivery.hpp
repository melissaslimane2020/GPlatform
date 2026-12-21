#pragma once
#include "../EventOutbox.hpp"
#include "../DistributedOutboxRetryWorker.hpp"
#include <functional>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <utility>
namespace GPlatform::Events::Detail {
struct DurableDelivery {
 template<class Factory>
 std::shared_ptr<DistributedOutboxRetryWorker> GetOrStart(
     EventOutbox* outbox,bool stopping,Factory&& factory) {
  if(!outbox||stopping) return {};
  std::scoped_lock lock(mutex);
  const auto existing=workers.find(outbox);
  if(existing!=workers.end()) return existing->second;
  auto worker=std::invoke(std::forward<Factory>(factory));
  if(worker) workers.emplace(outbox,std::move(worker));
  return workers.at(outbox);
 }
 std::mutex mutex;
 std::unordered_map<EventOutbox*,std::shared_ptr<DistributedOutboxRetryWorker>> workers;
};
}
