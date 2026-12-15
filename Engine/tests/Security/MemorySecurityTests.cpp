#include "Engine/Memory/Allocator.hpp"
#include "Engine/Memory/PmrMemoryResource.hpp"
#include <cassert>
#include <cstddef>
#include <limits>
#include <memory_resource>
int main(){
 Engine::HeapAllocator heap;
 assert(heap.allocate(16,3)==nullptr);
 assert(heap.allocate(0)==nullptr);
 assert(heap.allocate(std::numeric_limits<std::size_t>::max())==nullptr);
 Engine::PoolAllocator pool(32,2);
 auto* block=pool.allocate(16,alignof(std::max_align_t));
 assert(block&&pool.available()==1);
 int foreign=0;pool.deallocate(&foreign);pool.deallocate(static_cast<std::byte*>(block)+1);
 assert(pool.available()==1);
 assert(pool.allocate(64)==nullptr);
 assert(pool.allocate(16,alignof(std::max_align_t)*2)==nullptr);
 pool.deallocate(block);pool.deallocate(block);assert(pool.available()==2);
 Engine::BudgetAllocator budget(heap,64);
 auto* p=budget.allocate(64);assert(p);
 budget.deallocate(&foreign);assert(budget.live_bytes()==64);
 assert(!budget.set_limit(32));
 budget.deallocate(p);budget.deallocate(p);
 assert(budget.live_bytes()==0&&budget.live_allocations()==0);
 Engine::GuardedAllocator guarded(heap,4096);
 auto* p1=static_cast<std::byte*>(guarded.allocate(32));assert(p1&&guarded.validate());
 p1[32]=std::byte{0};assert(!guarded.validate());guarded.deallocate(p1);assert(guarded.stats().buffer_overflows>=1);
 guarded.deallocate(p1);assert(guarded.stats().double_frees==1);
 auto* p2=static_cast<std::byte*>(guarded.allocate(24));assert(p2);guarded.deallocate(p2);p2[0]=std::byte{0};assert(!guarded.validate());assert(guarded.stats().use_after_free>=1);
 guarded.drain_quarantine();
 Engine::PmrMemoryResource resource(budget);
 std::pmr::polymorphic_allocator<std::byte> allocator(&resource);
 auto* bytes=allocator.allocate(16);allocator.deallocate(bytes,16);
 assert(budget.live_allocations()==0);
}
