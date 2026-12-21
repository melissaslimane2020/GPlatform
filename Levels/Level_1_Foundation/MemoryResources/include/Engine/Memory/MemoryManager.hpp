#pragma once
#include "Engine/Memory/Allocator.hpp"
#include "Engine/Memory/MemoryConfig.hpp"
#include "Engine/Memory/MemoryErrors.hpp"
#include "Engine/Memory/LinearArena.hpp"
#include <atomic>
#include <array>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>
namespace Engine {
class MemoryManager {
 void end_operation() noexcept;
public:
 enum class State : std::uint8_t { Running, Stopping, Stopped };
 template<class Resource>
 class ResourceLease final {
  MemoryManager* owner_{};
  Resource* resource_{};
  friend class MemoryManager;
  ResourceLease(MemoryManager* owner, Resource* resource) noexcept
   : owner_(owner), resource_(resource) {}
 public:
  ResourceLease() noexcept = default;
  ResourceLease(const ResourceLease&) = delete;
  ResourceLease& operator=(const ResourceLease&) = delete;
  ResourceLease(ResourceLease&& other) noexcept
   : owner_(std::exchange(other.owner_, nullptr)),
     resource_(std::exchange(other.resource_, nullptr)) {}
  ResourceLease& operator=(ResourceLease&& other) noexcept {
   if(this != &other) {
    reset();
    owner_ = std::exchange(other.owner_, nullptr);
    resource_ = std::exchange(other.resource_, nullptr);
   }
   return *this;
  }
  ~ResourceLease() { reset(); }
  void reset() noexcept {
   if(owner_) owner_->end_operation();
   owner_ = nullptr;
   resource_ = nullptr;
  }
  [[nodiscard]] Resource* get() const noexcept { return resource_; }
  [[nodiscard]] Resource& operator*() const noexcept { return *resource_; }
  [[nodiscard]] Resource* operator->() const noexcept { return resource_; }
  [[nodiscard]] explicit operator bool() const noexcept { return resource_ != nullptr; }
 };
 using ArenaLease = ResourceLease<LinearArena>;
 using PoolLease = ResourceLease<PoolAllocator>;

 struct LatencyPercentiles {
  std::uint64_t samples{}, total_nanoseconds{};
  std::uint64_t p50_nanoseconds{}, p95_nanoseconds{}, p99_nanoseconds{};
 };
 struct DiagnosticsSnapshot {
  LatencyPercentiles allocation_latency, deallocation_latency;
  std::uint64_t allocation_failures{};
  std::size_t live_allocations{}, live_bytes{}, peak_bytes{};
  EngineResourceGovernor::Snapshot resources;
 };
 struct PoolSnapshot {
  std::string name;
  std::size_t backing_bytes{},metadata_bytes{},capacity_blocks{},available_blocks{},in_use_blocks{},peak_in_use_blocks{};
  std::size_t in_use_bytes{},peak_in_use_bytes{};
  std::uint64_t acquire_failures{};
 };
private:
 struct PoolEntry { EngineResourceGovernor::Reservation reservation; std::unique_ptr<PoolAllocator> allocator; };
 HeapAllocator heap_;
 EngineResourceGovernor governor_;
 GovernedAllocator governed_;
 TrackingAllocator tracked_;
 struct CategorizedAllocation { AllocationRecord record; EngineResourceGovernor::Reservation reservation; };
 std::map<std::string,PoolEntry,std::less<>> pools_;
 std::map<std::string,std::unique_ptr<LinearArena>,std::less<>> arenas_;
 mutable std::mutex mutex_;
 mutable std::mutex categorized_mutex_;
 std::unordered_map<void*,CategorizedAllocation> categorized_live_;
 std::size_t default_arena_size_{4u*1024u*1024u};
 static constexpr std::uint64_t OperationClosedBit = std::uint64_t{1} << 63;
 static constexpr std::uint64_t OperationCountMask = OperationClosedBit - 1;
 std::atomic<State> state_{State::Running};
 std::atomic<std::uint64_t> active_operations_{0};
 mutable std::mutex lifecycle_mutex_;
 std::condition_variable lifecycle_cv_;
 struct LatencyHistogram {
  std::array<std::atomic<std::uint64_t>,64> buckets{};
  std::atomic<std::uint64_t> samples{0}, total_nanoseconds{0};
  void observe(std::uint64_t nanoseconds) noexcept;
  [[nodiscard]] LatencyPercentiles snapshot() const noexcept;
 };
 std::atomic<bool> diagnostics_enabled_{false};
 LatencyHistogram allocation_latency_, deallocation_latency_;
 std::atomic<std::uint64_t> allocation_failures_{0};

 bool begin_operation() noexcept;
 bool begin_cleanup_operation() noexcept;
 class OperationGuard final {
  MemoryManager* owner_{};
 public:
  explicit OperationGuard(MemoryManager& owner) noexcept
   : owner_(owner.begin_operation() ? &owner : nullptr) {}
  ~OperationGuard() { if(owner_) owner_->end_operation(); }
  explicit operator bool() const noexcept { return owner_ != nullptr; }
  OperationGuard(const OperationGuard&) = delete;
  OperationGuard& operator=(const OperationGuard&) = delete;
 };
public:
 explicit MemoryManager(std::size_t global_limit=256u*1024u*1024u);
 explicit MemoryManager(const MemoryConfig& config);
 std::size_t default_arena_size()const noexcept{return default_arena_size_;}
 ~MemoryManager();
 [[nodiscard]] State state() const noexcept { return state_.load(std::memory_order_acquire); }
 void set_diagnostics_enabled(bool enabled) noexcept {
  diagnostics_enabled_.store(enabled, std::memory_order_release);
 }
 [[nodiscard]] bool diagnostics_enabled() const noexcept {
  return diagnostics_enabled_.load(std::memory_order_acquire);
 }
 [[nodiscard]] DiagnosticsSnapshot diagnostics_snapshot() const;
 [[nodiscard]] bool Shutdown() noexcept;
 void* allocate(std::size_t bytes,std::size_t alignment=alignof(std::max_align_t));
 void* allocate(std::string_view category,std::size_t bytes,std::size_t alignment=alignof(std::max_align_t));
 void deallocate(void* p)noexcept;
 bool set_global_limit(std::size_t bytes)noexcept;
 bool set_category_limit(std::string category,std::size_t bytes);
 bool set_category_reserved_quota(std::string category,std::size_t bytes);
 EngineResourceGovernor::Snapshot resource_snapshot()const{return governor_.snapshot();}
 MemoryResult create_pool(std::string name,std::size_t block_size,std::size_t blocks);
 MemoryResult create_arena(std::string name,std::size_t bytes=0);
 // Preferred access: leases participate in the manager shutdown barrier.
 // Shutdown/destruction waits until every lease has been reset or destroyed.
 [[nodiscard]] ArenaLease lease_arena(std::string_view name) noexcept;
 [[nodiscard]] PoolLease lease_pool(std::string_view name) noexcept;
 [[deprecated("Use lease_arena() to participate in MemoryManager lifetime tracking")]]
 LinearArena* arena(std::string_view name)noexcept;
 [[deprecated("Use lease_pool() to participate in MemoryManager lifetime tracking")]]
 PoolAllocator* pool(std::string_view name)noexcept;
 std::optional<PoolSnapshot> pool_snapshot(std::string_view name)const;
 void* allocate_from_pool(std::string_view name,std::size_t bytes,std::size_t alignment=alignof(std::max_align_t))noexcept;
 void deallocate_to_pool(std::string_view name,void* p)noexcept;
 std::size_t live_allocations()const;
 std::size_t live_bytes()const;
 std::size_t peak_bytes()const{return governor_.snapshot().global_peak;}
 std::vector<std::pair<void*,AllocationRecord>> leaks()const;
};
}
