#pragma once
#include "Engine/Memory/Allocator.hpp"
#include <memory_resource>
#include <memory>
#include <stdexcept>
#include <new>
namespace Engine {
// Adapts an Engine allocator to standard C++ PMR containers. The allocator must outlive every container using this resource.
class PmrMemoryResource final : public std::pmr::memory_resource {
 IAllocator& allocator_;
 void* do_allocate(std::size_t bytes,std::size_t alignment) override {
  if(void* p=allocator_.allocate(bytes,alignment)) return p;
  throw std::bad_alloc{};
 }
 void do_deallocate(void* p,std::size_t bytes,std::size_t alignment) override { allocator_.deallocate(p,bytes,alignment); }
 bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override { return this==&other; }
public:
 explicit PmrMemoryResource(IAllocator& allocator) noexcept : allocator_(allocator) {}
};
}
