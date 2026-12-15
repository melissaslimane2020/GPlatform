#pragma once
#include "Engine/Memory/Allocator.hpp"
#include "Engine/Core/Error.hpp"
#include <map>
#include <memory>
#include <string>
#include <string_view>
namespace Engine {
class MemoryManager{HeapAllocator heap_;TrackingAllocator tracked_{heap_};std::map<std::string,std::unique_ptr<PoolAllocator>,std::less<>> pools_;mutable std::mutex mutex_;
public:void* allocate(std::size_t bytes,std::size_t alignment=alignof(std::max_align_t)){return tracked_.allocate(bytes,alignment);}void deallocate(void* p)noexcept{tracked_.deallocate(p);}Result<void> create_pool(std::string name,std::size_t block_size,std::size_t blocks);PoolAllocator* pool(std::string_view name)noexcept;void* allocate_from_pool(std::string_view name,std::size_t bytes,std::size_t alignment=alignof(std::max_align_t))noexcept;void deallocate_to_pool(std::string_view name,void* p)noexcept;std::size_t live_allocations()const{return tracked_.live_allocations();}std::size_t live_bytes()const{return tracked_.live_bytes();}std::size_t peak_bytes()const{return tracked_.peak_bytes();}auto leaks()const{return tracked_.leaks();}};
}
