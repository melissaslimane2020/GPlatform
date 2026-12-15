#include "Engine/Memory/Memory.hpp"
#include <cassert>
#include <cstdint>
#include <limits>
#include <thread>

struct TestResource { explicit TestResource(int n):value(n){} int value; };

int main(){
 Engine::HeapAllocator heap;
 Engine::BudgetAllocator budget(heap,128);
 void* p=budget.allocate(64,64); assert(p); assert(reinterpret_cast<std::uintptr_t>(p)%64==0);
 assert(!budget.allocate(65)); budget.deallocate(p); assert(budget.live_bytes()==0);

 Engine::LinearArena linear(256);
 void* linear_aligned=linear.allocate(32,64);
 assert(linear_aligned && reinterpret_cast<std::uintptr_t>(linear_aligned)%64==0);
 const auto linear_used=linear.used();
 assert(!linear.allocate(std::numeric_limits<std::size_t>::max(),8));
 assert(linear.used()==linear_used);
 assert(!linear.allocate(1,3));
 assert(!linear.allocate(1024,8));
 assert(linear.used()==linear_used);
 linear.reset(); assert(linear.used()==0 && linear.remaining()==linear.capacity());

 Engine::StackArena arena(256); auto first=arena.allocate(24,16); assert(first);
 auto mark=arena.mark(); assert(arena.allocate(32)); assert(arena.rewind(mark)); assert(arena.used()==mark.offset);
 { Engine::ArenaScope scope(arena); assert(arena.allocate(16)); } assert(arena.used()==mark.offset);

 Engine::FrameArena frame(256);
 assert(frame.frame_index()==0);
 assert(frame.allocate(48,16));
 assert(frame.used()>=48);
 frame.begin_frame();
 assert(frame.frame_index()==1 && frame.used()==0);
 assert(frame.allocate(64,32));

 Engine::DoubleBufferedArena double_buffer(256);
 assert(double_buffer.allocate(64,16));
 assert(double_buffer.used()>=64);
 double_buffer.begin_frame();
 assert(double_buffer.frame_index()==1 && double_buffer.used()==0);
 assert(double_buffer.allocate(32,16));
 double_buffer.begin_frame();
 assert(double_buffer.frame_index()==2 && double_buffer.used()==0);

 Engine::ThreadLocalArena thread_arena(128);
 assert(thread_arena.is_owner_thread());
 assert(thread_arena.allocate(16));
 bool foreign_allocation_rejected=false;
 bool foreign_reset_rejected=false;
 std::thread foreign([&] {
     foreign_allocation_rejected = thread_arena.allocate(8)==nullptr;
     foreign_reset_rejected = !thread_arena.reset();
 });
 foreign.join();
 assert(foreign_allocation_rejected && foreign_reset_rejected);
 assert(thread_arena.used()>=16);

 Engine::ResourceManager resources; auto h=resources.create<TestResource>(42); auto pin=resources.get(h);
 assert(pin&&pin->value==42); assert(resources.destroy(h)); assert(!resources.get(h)); assert(resources.live_count()==0);
 assert(pin->value==42);
 auto replacement=resources.create<TestResource>(7); assert(replacement.index==h.index); assert(replacement.generation!=h.generation);
 assert(!resources.get(h)); assert(resources.get(replacement)->value==7);

 auto weak=resources.weak(replacement);
 auto lease=resources.lease(replacement);
 assert(weak.handle()==replacement && !weak.expired());
 assert(lease && lease->value==7 && lease.handle()==replacement);
 assert(resources.destroy(replacement));
 assert(!resources.get(replacement));
 assert(!weak.expired()); // The lease still owns the object after registry removal.
 lease.reset();
 assert(weak.expired());
 assert(!weak.lock());
 return 0;
}