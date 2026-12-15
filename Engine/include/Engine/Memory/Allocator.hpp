#pragma once
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>
namespace Engine {
class IAllocator{public:virtual ~IAllocator()=default;virtual void* allocate(std::size_t bytes,std::size_t alignment=alignof(std::max_align_t))=0;virtual void deallocate(void*,std::size_t bytes=0,std::size_t alignment=alignof(std::max_align_t))noexcept=0;};
class HeapAllocator final:public IAllocator{public:void* allocate(std::size_t,std::size_t)override;void deallocate(void*,std::size_t,std::size_t)noexcept override;};
struct AllocationRecord{std::size_t bytes{},alignment{};};
class TrackingAllocator final:public IAllocator{IAllocator& upstream_;mutable std::mutex mutex_;std::unordered_map<void*,AllocationRecord> live_;std::size_t live_bytes_{},peak_bytes_{};
public:explicit TrackingAllocator(IAllocator& a):upstream_(a){}~TrackingAllocator()override;void* allocate(std::size_t,std::size_t)override;void deallocate(void*,std::size_t,std::size_t)noexcept override;std::vector<std::pair<void*,AllocationRecord>> leaks()const;std::size_t live_allocations()const;std::size_t live_bytes()const;std::size_t peak_bytes()const;};
// Enforces a hard byte budget across concurrent callers. Unknown and duplicate frees are ignored.
class BudgetAllocator final:public IAllocator{
 IAllocator& upstream_;mutable std::mutex mutex_;std::unordered_map<void*,AllocationRecord> live_;std::size_t limit_,live_bytes_{},peak_bytes_{};
public:
 explicit BudgetAllocator(IAllocator& upstream,std::size_t byte_limit):upstream_(upstream),limit_(byte_limit){}
 ~BudgetAllocator()override;
 BudgetAllocator(const BudgetAllocator&)=delete;BudgetAllocator& operator=(const BudgetAllocator&)=delete;
 void* allocate(std::size_t,std::size_t)override;void deallocate(void*,std::size_t,std::size_t)noexcept override;
 bool set_limit(std::size_t)noexcept;std::size_t limit()const noexcept;std::size_t live_bytes()const noexcept;std::size_t peak_bytes()const noexcept;std::size_t live_allocations()const noexcept;
};
class PoolAllocator final:public IAllocator{struct Node{Node* next;};std::byte* storage_{};Node* free_{};std::size_t block_size_{},capacity_{},available_{};std::vector<std::uint8_t> in_use_;mutable std::mutex mutex_;
public:PoolAllocator(std::size_t block_size,std::size_t blocks);~PoolAllocator()override;PoolAllocator(const PoolAllocator&)=delete;PoolAllocator& operator=(const PoolAllocator&)=delete;void* allocate(std::size_t,std::size_t)override;void deallocate(void*,std::size_t,std::size_t)noexcept override;std::size_t available()const noexcept;};
}
