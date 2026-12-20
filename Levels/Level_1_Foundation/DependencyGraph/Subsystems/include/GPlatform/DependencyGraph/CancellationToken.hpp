#pragma once
#include <atomic>
#include <memory>
namespace GPlatform::DependencyGraph {
class CancellationToken final {
 std::shared_ptr<std::atomic_bool> state_{std::make_shared<std::atomic_bool>(false)};
public:
 CancellationToken()=default;
 void Cancel()const noexcept{state_->store(true,std::memory_order_release);}
 bool IsCancellationRequested()const noexcept{return state_->load(std::memory_order_acquire);}
};
}