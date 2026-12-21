#pragma once
#include "../EventContext.hpp"
#include "../EventSubscriptionOptions.hpp"
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <typeindex>
#include <unordered_map>
#include <vector>
namespace GPlatform::Events::Detail {
struct SubscriptionRegistry {
 struct ConsumerBudget {
  std::shared_ptr<std::recursive_mutex> gate=std::make_shared<std::recursive_mutex>();
  std::condition_variable_any idle;
  std::size_t inFlight=0,asyncInFlight=0,asyncQueued=0,maxInFlight=16,maxAsyncInFlight=1,maxPendingDeliveries=128;
  std::uint64_t nextAdmissionTicket=0;
  std::deque<std::uint64_t> waiting;
  std::atomic<std::uint64_t> delivered{0},failed{0},admissionRejected{0},slowCallbacks{0};
 };
 struct Slot {
  std::shared_ptr<std::atomic_bool> active=std::make_shared<std::atomic_bool>(true);
  std::shared_ptr<ConsumerBudget> budget;
  std::shared_ptr<std::recursive_mutex> gate=std::make_shared<std::recursive_mutex>();
  std::condition_variable_any idle;
  std::atomic_bool paused{false};
  std::size_t inFlight=0;
  std::uint64_t nextAdmissionTicket=0;
  std::deque<std::uint64_t> waiting;
  std::function<void(const void*,const EventContext&)> callback;
  std::function<bool(const void*)> filter;
  EventSubscriptionOptions options;
 };
 mutable std::mutex mutex;
 std::unordered_map<std::type_index,std::vector<std::shared_ptr<Slot>>> slots;
 std::unordered_map<std::string,std::weak_ptr<ConsumerBudget>> consumerBudgets;
};
}
