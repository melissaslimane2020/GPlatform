#include "Engine/Memory/MemoryManager.hpp"
#include "Engine/Memory/PmrMemoryResource.hpp"
#include "Engine/Memory/LinearArena.hpp"
#include <cassert>
#include <cstdint>
#include <memory_resource>
#include <string>
#include <vector>
int main(){
 Engine::MemoryManager manager;
 assert(manager.create_pool("scene-components",64,32));
 std::vector<void*> blocks;
 for(int i=0;i<32;++i){auto* p=manager.allocate_from_pool("scene-components",48);assert(p);blocks.push_back(p);}
 assert(manager.allocate_from_pool("scene-components",48)==nullptr);
 for(auto* p:blocks)manager.deallocate_to_pool("scene-components",p);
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
