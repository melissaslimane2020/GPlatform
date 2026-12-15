#pragma once
#include "Engine/Memory/Allocator.hpp"
#include "Engine/Core/Error.hpp"
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <string_view>
namespace Engine {
class MemoryManager {
 struct PoolEntry { std::unique_ptr<PoolAllocator> allocator; EngineResourceGovernor::Reservation reservation; };
 HeapAllocator heap_;
 EngineResourceGovernor governor_;
 GovernedAllocator governed_;
 TrackingAllocator tracked_;
 std::map<std::string,PoolEntry,std::less<>> pools_;
 mutable std::mutex mutex_;
public:
 explicit MemoryManager(std::size_t global_limit=256u*1024u*1024u);
 void* allocate(std::size_t bytes,std::size_t alignment=alignof(std::max_align_t)){return tracked_.allocate(bytes,alignment);}
 void deallocate(void* p)noexcept{tracked_.deallocate(p);}
 bool set_global_limit(std::size_t bytes)noexcept{return governor_.set_global_limit(bytes);}
 bool set_category_limit(std::string category,std::size_t bytes){return governor_.set_category_limit(std::move(category),bytes);}
 EngineResourceGovernor::Snapshot resource_snapshot()const{return governor_.snapshot();}
 Result<void> create_pool(std::string name,std::size_t block_size,std::size_t blocks);
 PoolAllocator* pool(std::string_view name)noexcept;
 void* allocate_from_pool(std::string_view name,std::size_t bytes,std::size_t alignment=alignof(std::max_align_t))noexcept;
 void deallocate_to_pool(std::string_view name,void* p)noexcept;
 std::size_t live_allocations()const{return tracked_.live_allocations();}
 std::size_t live_bytes()const{return tracked_.live_bytes();}
 std::size_t peak_bytes()const{return tracked_.peak_bytes();}
 auto leaks()const{return tracked_.leaks();}
};
}
