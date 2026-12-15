#include "Engine/Memory/Memory.hpp"
#include <cassert>
#include <cstdint>
struct TestResource { explicit TestResource(int n):value(n){} int value; };
int main(){
 Engine::HeapAllocator heap;
 Engine::BudgetAllocator budget(heap,128);
 void* p=budget.allocate(64,64); assert(p); assert(reinterpret_cast<std::uintptr_t>(p)%64==0);
 assert(!budget.allocate(65)); budget.deallocate(p); assert(budget.live_bytes()==0);
 Engine::StackArena arena(256); auto first=arena.allocate(24,16); assert(first);
 auto mark=arena.mark(); assert(arena.allocate(32)); assert(arena.rewind(mark)); assert(arena.used()==mark.offset);
 { Engine::ArenaScope scope(arena); assert(arena.allocate(16)); } assert(arena.used()==mark.offset);
 Engine::ResourceManager resources; auto h=resources.create<TestResource>(42); auto pin=resources.get(h);
 assert(pin&&pin->value==42); assert(resources.destroy(h)); assert(!resources.get(h)); assert(resources.live_count()==0);
 assert(pin->value==42);
 auto replacement=resources.create<TestResource>(7); assert(replacement.index==h.index); assert(replacement.generation!=h.generation);
 assert(!resources.get(h)); assert(resources.get(replacement)->value==7);
 return 0;
}