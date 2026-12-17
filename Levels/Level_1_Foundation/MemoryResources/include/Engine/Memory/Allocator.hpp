#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>
#include "Engine/Memory/IAllocator.hpp"
#include "Engine/Memory/EngineResourceGovernor.hpp"
namespace Engine {
class HeapAllocator final:public IAllocator{public:void* allocate(std::size_t,std::size_t=alignof(std::max_align_t))override;void deallocate(void*,std::size_t=0,std::size_t=alignof(std::max_align_t))noexcept override;};
struct AllocationRecord{std::size_t bytes{},alignment{};};

 // Applies governor quotas to each real upstream allocation. The governor
 // facade must outlive this allocator; each reservation independently retains
 // its accounting control block until release.
 class GovernedAllocator final:public IAllocator {
  struct Record { std::size_t bytes{},alignment{}; EngineResourceGovernor::Reservation reservation; };
  IAllocator& upstream_; EngineResourceGovernor& governor_; std::string category_;
  mutable std::mutex mutex_; std::unordered_map<void*,Record> live_;
 public:
  GovernedAllocator(IAllocator& upstream,EngineResourceGovernor& governor,std::string category)
   :upstream_(upstream),governor_(governor),category_(std::move(category)){}
  ~GovernedAllocator()override;
  GovernedAllocator(const GovernedAllocator&)=delete; GovernedAllocator& operator=(const GovernedAllocator&)=delete;
  void* allocate(std::size_t,std::size_t=alignof(std::max_align_t))override;
  void deallocate(void*,std::size_t=0,std::size_t=alignof(std::max_align_t))noexcept override;
  std::size_t live_allocations()const noexcept;
 };

class TrackingAllocator final:public IAllocator{IAllocator& upstream_;mutable std::mutex mutex_;std::unordered_map<void*,AllocationRecord> live_;std::size_t live_bytes_{},peak_bytes_{};
public:explicit TrackingAllocator(IAllocator& a):upstream_(a){}~TrackingAllocator()override;void* allocate(std::size_t,std::size_t=alignof(std::max_align_t))override;void deallocate(void*,std::size_t=0,std::size_t=alignof(std::max_align_t))noexcept override;std::vector<std::pair<void*,AllocationRecord>> leaks()const;std::size_t live_allocations()const;std::size_t live_bytes()const;std::size_t peak_bytes()const;};
// Enforces a hard byte budget across concurrent callers. Unknown and duplicate frees are ignored.
class BudgetAllocator final:public IAllocator{
 IAllocator& upstream_;mutable std::mutex mutex_;std::unordered_map<void*,AllocationRecord> live_;std::size_t limit_,live_bytes_{},reserved_bytes_{},peak_bytes_{};
public:
 explicit BudgetAllocator(IAllocator& upstream,std::size_t byte_limit):upstream_(upstream),limit_(byte_limit){}
 ~BudgetAllocator()override;
 BudgetAllocator(const BudgetAllocator&)=delete;BudgetAllocator& operator=(const BudgetAllocator&)=delete;
 void* allocate(std::size_t,std::size_t=alignof(std::max_align_t))override;void deallocate(void*,std::size_t=0,std::size_t=alignof(std::max_align_t))noexcept override;
 bool set_limit(std::size_t)noexcept;std::size_t limit()const noexcept;std::size_t live_bytes()const noexcept;std::size_t peak_bytes()const noexcept;std::size_t live_allocations()const noexcept;
};
enum class MemoryViolation : std::uint8_t { None, BufferUnderflow, BufferOverflow, UseAfterFree, DoubleFree, InvalidFree };
struct MemorySafetyStats { std::size_t live_allocations{},live_bytes{},quarantined_allocations{},quarantined_bytes{}; std::uint64_t buffer_underflows{},buffer_overflows{},use_after_free{},double_frees{},invalid_frees{}; MemoryViolation last_violation{MemoryViolation::None}; };
class GuardedAllocator final:public IAllocator {
 struct Block{void* raw{};std::byte* user{};std::size_t bytes{},total{},alignment{};};
 IAllocator& upstream_;mutable std::mutex mutex_;std::unordered_map<void*,Block> live_,freed_;std::deque<Block> quarantine_;std::size_t quarantine_limit_,quarantine_bytes_{},live_bytes_{};MemorySafetyStats stats_{};
 static constexpr std::size_t GuardSize=16;
 bool guards_intact(const Block&)const noexcept;bool freed_pattern_intact(const Block&)const noexcept;void record_violation(MemoryViolation)noexcept;void release_oldest()noexcept;
public:
 explicit GuardedAllocator(IAllocator&,std::size_t quarantine_limit_bytes=1024*1024)noexcept;~GuardedAllocator()override;
 GuardedAllocator(const GuardedAllocator&)=delete;GuardedAllocator& operator=(const GuardedAllocator&)=delete;
 void* allocate(std::size_t,std::size_t=alignof(std::max_align_t))override;void deallocate(void*,std::size_t=0,std::size_t=alignof(std::max_align_t))noexcept override;
 bool validate()noexcept;MemorySafetyStats stats()const noexcept;void set_quarantine_limit(std::size_t)noexcept;void drain_quarantine()noexcept;
};
class PoolAllocator final : public IAllocator {
    struct Node { Node* next; };
    HeapAllocator owned_allocator_;
    IAllocator* upstream_{};
    std::byte* storage_{};
    Node* free_{};
    std::size_t block_size_{}, capacity_{}, available_{};
    std::size_t peak_used_{};
    std::uint64_t acquire_failures_{};
    std::uint8_t* in_use_{};
    std::size_t metadata_bytes_{};
    mutable std::mutex mutex_;
    void initialize(std::size_t block_size, std::size_t blocks);

public:
    struct Snapshot {
        std::size_t block_size{};
        std::size_t capacity_blocks{};
        std::size_t available_blocks{};
        std::size_t in_use_blocks{};
        std::size_t peak_in_use_blocks{};
        std::uint64_t acquire_failures{};
        std::size_t backing_bytes{};
        std::size_t metadata_bytes{};
        std::size_t in_use_bytes{};
        std::size_t peak_in_use_bytes{};
    };

    PoolAllocator(std::size_t block_size, std::size_t blocks);
    PoolAllocator(std::size_t block_size, std::size_t blocks, IAllocator& upstream);
    ~PoolAllocator() override;
    PoolAllocator(const PoolAllocator&) = delete;
    PoolAllocator& operator=(const PoolAllocator&) = delete;
    void* allocate(std::size_t, std::size_t = alignof(std::max_align_t)) override;
    void deallocate(void*, std::size_t = 0,
                    std::size_t = alignof(std::max_align_t)) noexcept override;
    std::size_t available() const noexcept;
    Snapshot snapshot() const noexcept;
};
}
