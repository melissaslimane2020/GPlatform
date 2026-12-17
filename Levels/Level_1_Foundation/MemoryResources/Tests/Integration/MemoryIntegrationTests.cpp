#include "Engine/Memory/MemoryManager.hpp"
#include "Engine/Memory/PmrMemoryResource.hpp"
#include "Engine/Memory/LinearArena.hpp"
#include <cassert>
#include <cstdint>
#include <memory_resource>
#include <string>
#include <vector>
int main(){
 Engine::MemoryManager limited(64);
 auto rejected_pool = limited.create_pool("oversized", 64, 2);
 assert(!rejected_pool && rejected_pool.code() == Engine::MemoryErrorCode::BudgetExceeded);
 auto rejected_arena = limited.create_arena("oversized-arena", 128);
 assert(!rejected_arena && rejected_arena.code() == Engine::MemoryErrorCode::OutOfMemory);
 assert(limited.resource_snapshot().global_used == 0);
 Engine::MemoryManager manager;
 assert(manager.create_pool("scene-components",64,32));
 std::vector<void*> blocks;
 for(int i=0;i<32;++i){auto* p=manager.allocate_from_pool("scene-components",48);assert(p);blocks.push_back(p);}
 assert(manager.allocate_from_pool("scene-components",48)==nullptr);
 auto full_snapshot=manager.pool_snapshot("scene-components");
 assert(full_snapshot && full_snapshot->capacity_blocks==32);
 assert(full_snapshot->in_use_blocks==32 && full_snapshot->available_blocks==0);
 assert(full_snapshot->peak_in_use_blocks==32 && full_snapshot->acquire_failures==1);
 assert(full_snapshot->in_use_bytes==2048 && full_snapshot->peak_in_use_bytes==2048);
 assert(full_snapshot->backing_bytes==2080 && full_snapshot->metadata_bytes==32);
 for(auto* p:blocks)manager.deallocate_to_pool("scene-components",p);
 auto empty_snapshot=manager.pool_snapshot("scene-components");
 assert(empty_snapshot && empty_snapshot->in_use_blocks==0);
 assert(empty_snapshot->available_blocks==32 && empty_snapshot->peak_in_use_blocks==32);
 assert(empty_snapshot->in_use_bytes==0 && empty_snapshot->peak_in_use_bytes==2048);
 assert(manager.pool("scene-components")->available()==32);
 auto* tracked=manager.allocate(256);assert(tracked&&manager.live_bytes()==256);
 manager.deallocate(tracked);assert(manager.live_allocations()==0);
 Engine::HeapAllocator heap;
 Engine::GuardedAllocator guarded(heap,8192);auto* resource=guarded.allocate(128,64);assert(resource&&reinterpret_cast<std::uintptr_t>(resource)%64==0);guarded.deallocate(resource);assert(guarded.validate());guarded.drain_quarantine();
 Engine::LinearArena frame(4096);
 Engine::BudgetAllocator budget(heap,2048);Engine::PmrMemoryResource pmr(budget);
 {std::pmr::vector<std::pmr::string> names(&pmr);names.emplace_back("mesh");names.emplace_back("material");assert(names.size()==2);}
 assert(budget.live_bytes()==0&&budget.live_allocations()==0);
 auto* scratch=frame.allocate(128,64);assert(scratch&&reinterpret_cast<std::uintptr_t>(scratch)%64==0);
 frame.reset();assert(frame.used()==0);
}
