#pragma once
#include "../EventBusTypes.hpp"
#include <atomic>
#include <mutex>
namespace GPlatform::Events::Detail {
struct LifecycleCoordinator {
 bool BeginStopping() noexcept {
  if(stopping.exchange(true,std::memory_order_acq_rel)) return false;
  lifecycle.store(EventBusState::Stopping,std::memory_order_release);
  return true;
 }
 std::atomic<EventBusState> lifecycle{EventBusState::Created};
 std::atomic_bool stopping{false};
 std::timed_mutex shutdownMutex;
};
}
