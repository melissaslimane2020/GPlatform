#pragma once
#include "../EventContext.hpp"
#include "../EventSubscriptionOptions.hpp"
#include <algorithm>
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

 void PruneInactive(std::type_index eventType) {
  std::scoped_lock lock(mutex);
  auto found=slots.find(eventType);
  if(found==slots.end()) return;
  std::erase_if(found->second,[](const auto& slot) {
   std::scoped_lock slotLock(*slot->gate);
   return !slot->active->load(std::memory_order_acquire)&&slot->inFlight==0;
  });
  if(found->second.empty()) slots.erase(found);
 }

 void DeactivateAll() noexcept {
  std::vector<std::shared_ptr<Slot>> snapshot;
  {
   std::scoped_lock lock(mutex);
   for(auto& [eventType,entries]:slots) {
    (void)eventType;
    snapshot.insert(snapshot.end(),entries.begin(),entries.end());
   }
   slots.clear();
  }
  for(auto& slot:snapshot) {
   std::scoped_lock slotLock(*slot->gate);
   slot->active->store(false,std::memory_order_release);
   slot->paused.store(false,std::memory_order_release);
   slot->idle.notify_all();
   if(slot->budget) slot->budget->idle.notify_all();
  }
 }
};
}
