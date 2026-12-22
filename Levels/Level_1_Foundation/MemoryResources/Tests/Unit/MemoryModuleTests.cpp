#include "Engine/Memory/Memory.hpp"
#include <cassert>
#include <cstddef>
#include <array>
#include <atomic>
#include <cstdint>
#include <limits>
#include <memory_resource>
#include <new>
#include <thread>
#include <vector>

struct TestResource { explicit TestResource(int n):value(n){} int value; };
struct LargeResource { std::array<std::byte,2048> payload{}; };
struct SharedBudgetDomain {
    Engine::HeapAllocator heap;
    Engine::BudgetAllocator budget;
    explicit SharedBudgetDomain(std::size_t limit) : budget(heap, limit) {}
};

class CountingMemoryResource final : public std::pmr::memory_resource {
    std::atomic<std::size_t> live_bytes_{0};
protected:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override {
        void* pointer = ::operator new(bytes, std::align_val_t(alignment));
        live_bytes_.fetch_add(bytes, std::memory_order_relaxed);
        return pointer;
    }
    void do_deallocate(void* pointer, std::size_t bytes,
                       std::size_t alignment) override {
        live_bytes_.fetch_sub(bytes, std::memory_order_relaxed);
        ::operator delete(pointer, std::align_val_t(alignment));
    }
    bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
        return this == &other;
    }
public:
    std::size_t live_bytes() const noexcept {
        return live_bytes_.load(std::memory_order_relaxed);
    }
};

struct ReentrantResource {
    Engine::ResourceManager* owner{};
    ~ReentrantResource() { if(owner) (void)owner->live_count(); }
};

int main(){
 Engine::HeapAllocator heap;
 Engine::BudgetAllocator budget(heap,128);
 void* p=budget.allocate(64,64); assert(p); assert(reinterpret_cast<std::uintptr_t>(p)%64==0);
 assert(!budget.allocate(65)); budget.deallocate(p); assert(budget.live_bytes()==0);

 // Arena backing storage can be charged to a caller-owned allocator.
 Engine::HeapAllocator arena_heap;
 Engine::BudgetAllocator arena_budget(arena_heap, 1024);
 {
     Engine::LinearArena governed_linear(128, arena_budget);
     assert(arena_budget.live_bytes() == 128);
     assert(governed_linear.allocate(32, 16));
 }
 assert(arena_budget.live_bytes() == 0);
 {
     Engine::StackArena governed_stack(96, arena_budget);
     assert(arena_budget.live_bytes() == 96);
     assert(governed_stack.allocate(32, 16));
 }
 assert(arena_budget.live_bytes() == 0);
 {
     Engine::FrameArena governed_frame(64, arena_budget);
     assert(arena_budget.live_bytes() == 64);
     assert(governed_frame.allocate(16, 16));
 }
 assert(arena_budget.live_bytes() == 0);
 {
     Engine::DoubleBufferedArena governed_double(32, arena_budget);
     assert(arena_budget.live_bytes() == 64);
     assert(governed_double.allocate(16, 16));
 }
 assert(arena_budget.live_bytes() == 0);
 {
     Engine::ThreadLocalArena governed_thread(48, arena_budget);
     assert(arena_budget.live_bytes() == 48);
     assert(governed_thread.allocate(16, 16));
 }
 assert(arena_budget.live_bytes() == 0);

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
 Engine::StackArena foreign_arena(256);
 const auto foreign_mark = foreign_arena.mark();
 assert(!arena.rewind(foreign_mark));
 const auto stale_mark = arena.mark();
 arena.reset();
 assert(!arena.rewind(stale_mark));
 assert(arena.used() == 0);
 mark = arena.mark();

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


 Engine::MemoryManager measured_memory(1024);
 measured_memory.set_diagnostics_enabled(true);
 void* measured_block = measured_memory.allocate(64);
 assert(measured_block);
 assert(measured_memory.allocate(2048) == nullptr);
 measured_memory.deallocate(measured_block);
 const auto measured = measured_memory.diagnostics_snapshot();
 assert(measured.allocation_latency.samples >= 2);
 assert(measured.deallocation_latency.samples == 1);
 assert(measured.allocation_failures >= 1);
 assert(measured.live_allocations == 0 && measured.live_bytes == 0);
 assert(measured.allocation_latency.p50_nanoseconds <= measured.allocation_latency.p95_nanoseconds);
 assert(measured.allocation_latency.p95_nanoseconds <= measured.allocation_latency.p99_nanoseconds);

 Engine::MemoryManager manager_reserved_quota(100);
 assert(manager_reserved_quota.set_category_limit("audio", 100));
 assert(manager_reserved_quota.set_category_reserved_quota("audio", 60));
 void* general_quota_allocation = manager_reserved_quota.allocate(40);
 assert(general_quota_allocation);
 assert(manager_reserved_quota.allocate(1) == nullptr);
 void* audio_quota_allocation = manager_reserved_quota.allocate("audio", 60);
 assert(audio_quota_allocation);
 manager_reserved_quota.deallocate(general_quota_allocation);
 manager_reserved_quota.deallocate(audio_quota_allocation);

 // Reserved quotas protect capacity for critical categories from unrelated
 // consumers while allowing the owning category to consume its own reservation.
 Engine::EngineResourceGovernor reserved_governor(100);
 assert(reserved_governor.set_category_limit("critical", 100));
 assert(reserved_governor.set_category_limit("general", 100));
 assert(reserved_governor.set_category_reserved_quota("critical", 60));
 auto general_forty = reserved_governor.try_reserve("general", 40);
 assert(general_forty);
 assert(!reserved_governor.try_reserve("general", 1));
 auto critical_sixty = reserved_governor.try_reserve("critical", 60);
 assert(critical_sixty);
 const auto reserved_snapshot = reserved_governor.snapshot();
 assert(reserved_snapshot.categories.at("critical").reserved == 60);
 assert(reserved_snapshot.global_used == 100);
 assert(!reserved_governor.set_global_limit(99));
 general_forty.reset();
 critical_sixty.reset();
 assert(reserved_governor.snapshot().global_used == 0);

 // Reservations own the governor's accounting control block and may safely
 // outlive the facade that originally issued them.
 Engine::EngineResourceGovernor::Reservation detached_reservation;
 {
     Engine::EngineResourceGovernor temporary_governor(128);
     assert(temporary_governor.set_category_limit("temporary", 128));
     detached_reservation = temporary_governor.try_reserve("temporary", 64);
     assert(detached_reservation);
     const auto snapshot = temporary_governor.snapshot();
     assert(snapshot.active_reservations == 1);
     assert(snapshot.total_reservations == 1);
     assert(snapshot.categories.at("temporary").active_reservations == 1);
 }
 detached_reservation.reset(); // The governor facade is already destroyed.
 assert(!detached_reservation);
 


 bool null_pmr_rejected = false;
 try {
     Engine::SharedMemoryResourceAllocator<int> invalid_resource(
         std::shared_ptr<std::pmr::memory_resource>{});
     (void)invalid_resource;
 } catch (const Engine::AllocationError&) {
     null_pmr_rejected = true;
 }
 assert(null_pmr_rejected);

 // PMR registry storage and shared resource-object control blocks retain their
 // memory resource even after the registry facade has been destroyed.
 auto counting_resource = std::make_shared<CountingMemoryResource>();
 std::weak_ptr<std::pmr::memory_resource> weak_counting_resource = counting_resource;
 std::shared_ptr<TestResource> surviving_resource;
 {
     Engine::ResourceManager pmr_resources(8, counting_resource);
     auto pmr_handle = pmr_resources.create<TestResource>(73);
     surviving_resource = pmr_resources.get(pmr_handle);
     assert(surviving_resource && surviving_resource->value == 73);
     assert(counting_resource->live_bytes() > 0);
     assert(pmr_resources.destroy(pmr_handle));
 }
 assert(counting_resource->live_bytes() > 0);
 counting_resource.reset();
 assert(!weak_counting_resource.expired());
 assert(surviving_resource && surviving_resource->value == 73);
 surviving_resource.reset();
 assert(weak_counting_resource.expired());


 // The PMR adapter can own a shared allocator domain, and a surviving resource
 // lease keeps that whole domain alive until the final control block is freed.
 auto shared_budget_domain = std::make_shared<SharedBudgetDomain>(4096);
 std::shared_ptr<Engine::IAllocator> shared_allocator(
     shared_budget_domain, &shared_budget_domain->budget);
 auto shared_pmr = std::make_shared<Engine::PmrMemoryResource>(shared_allocator);
 std::weak_ptr<std::pmr::memory_resource> weak_shared_pmr = shared_pmr;
 std::shared_ptr<TestResource> pmr_survivor;
 {
     Engine::ResourceManager pmr_manager(4, shared_pmr);
     auto handle = pmr_manager.create<TestResource>(91);
     pmr_survivor = pmr_manager.get(handle);
     assert(pmr_survivor && shared_budget_domain->budget.live_bytes() > 0);
     assert(pmr_manager.destroy(handle));
 }
 shared_pmr.reset();
 shared_allocator.reset();
 assert(!weak_shared_pmr.expired());
 pmr_survivor.reset();
 assert(weak_shared_pmr.expired());
 assert(shared_budget_domain->budget.live_bytes() == 0);
 shared_budget_domain.reset();

 // MemoryConfig is consumed by both the allocator manager and typed registry.
 Engine::MemoryConfig memory_config;
 memory_config.global_budget = 1024;
 memory_config.default_arena_size = 256;
 memory_config.max_resource_count = 2;
 Engine::MemoryManager configured_memory(memory_config);
 assert(configured_memory.resource_snapshot().global_limit == 1024);
 assert(configured_memory.default_arena_size() == 256);
 assert(configured_memory.create_arena("frame-default"));
 auto configured_arena = configured_memory.lease_arena("frame-default");
 assert(configured_arena && configured_arena->capacity() == 256);
 assert(configured_memory.resource_snapshot().global_used == 256);
 assert(configured_memory.live_bytes() == 256);
 assert(configured_arena->allocate(64, 32));
 assert(!configured_memory.create_arena("frame-default"));
 assert(configured_memory.create_arena("scratch", 128));
 auto scratch_arena = configured_memory.lease_arena("scratch");
 assert(scratch_arena && scratch_arena->capacity() == 128);
 assert(configured_memory.resource_snapshot().global_used == 384);
 Engine::MemoryManager shutdown_manager(256);
 void* shutdown_allocation = shutdown_manager.allocate(32);
 assert(shutdown_allocation && shutdown_manager.state()==Engine::MemoryManager::State::Running);
 assert(shutdown_manager.Shutdown());
 assert(shutdown_manager.state()==Engine::MemoryManager::State::Stopped);
 assert(shutdown_manager.Shutdown()); // Shutdown is idempotent.
 assert(shutdown_manager.allocate(16)==nullptr);
 assert(!shutdown_manager.set_global_limit(512));
 const auto rejected_arena = shutdown_manager.create_arena("after-shutdown",64);
 assert(!rejected_arena && rejected_arena.code()==Engine::MemoryErrorCode::ShuttingDown);
 const auto rejected_pool = shutdown_manager.create_pool("after-shutdown",32,4);
 assert(!rejected_pool && rejected_pool.code()==Engine::MemoryErrorCode::ShuttingDown);
 shutdown_manager.deallocate(shutdown_allocation); // Cleanup remains legal after admission closes.
 assert(shutdown_manager.live_allocations()==0);

 Engine::MemoryManager pool_shutdown_manager(4096);
 assert(pool_shutdown_manager.create_pool("shutdown-pool",64,2));
 void* checked_out = pool_shutdown_manager.allocate_from_pool("shutdown-pool",32);
 assert(checked_out);
 assert(pool_shutdown_manager.Shutdown());
 assert(!pool_shutdown_manager.lease_pool("shutdown-pool"));
 assert(pool_shutdown_manager.allocate_from_pool("shutdown-pool",32)==nullptr);
 pool_shutdown_manager.deallocate_to_pool("shutdown-pool",checked_out);
 const auto shutdown_pool_stats = pool_shutdown_manager.pool_snapshot("shutdown-pool");
 assert(shutdown_pool_stats && shutdown_pool_stats->available_blocks==2);

 Engine::MemoryManager missing_lease_manager(256);
 assert(!missing_lease_manager.lease_arena("missing"));
 assert(!missing_lease_manager.lease_pool("missing"));
 assert(missing_lease_manager.Shutdown());

 // A resource lease is part of the shutdown barrier. The manager cannot
 // finish shutdown while a caller can still dereference an arena or pool.
 Engine::MemoryManager leased_manager(4096);
 assert(leased_manager.create_arena("leased-arena", 128));
 assert(leased_manager.create_pool("leased-pool", 32, 4));
 auto arena_lease = leased_manager.lease_arena("leased-arena");
 auto pool_lease = leased_manager.lease_pool("leased-pool");
 assert(arena_lease && pool_lease);
 assert(arena_lease->capacity() == 128);
 assert(pool_lease->snapshot().capacity_blocks == 4);
 std::atomic<bool> lease_shutdown_finished{false};
 std::thread lease_shutdown([&] {
     assert(leased_manager.Shutdown());
     lease_shutdown_finished.store(true, std::memory_order_release);
 });
 while (leased_manager.state() == Engine::MemoryManager::State::Running)
     std::this_thread::yield();
 assert(leased_manager.state() == Engine::MemoryManager::State::Stopping);
 assert(arena_lease->capacity() == 128);
 assert(pool_lease->snapshot().capacity_blocks == 4);
 assert(!lease_shutdown_finished.load(std::memory_order_acquire));
 arena_lease.reset();
 assert(!lease_shutdown_finished.load(std::memory_order_acquire));
 pool_lease.reset();
 lease_shutdown.join();
 assert(lease_shutdown_finished.load(std::memory_order_acquire));
 assert(leased_manager.state() == Engine::MemoryManager::State::Stopped);

 Engine::MemoryManager concurrent_shutdown(4096);
 std::atomic<bool> shutdown_worker_ready{false};
 std::thread shutdown_worker([&] {
     shutdown_worker_ready.store(true, std::memory_order_release);
     while (concurrent_shutdown.state()==Engine::MemoryManager::State::Running) {
         if (void* allocation = concurrent_shutdown.allocate(16))
             concurrent_shutdown.deallocate(allocation);
     }
 });
 while (!shutdown_worker_ready.load(std::memory_order_acquire)) std::this_thread::yield();
 assert(concurrent_shutdown.Shutdown());
 shutdown_worker.join();
 assert(concurrent_shutdown.state()==Engine::MemoryManager::State::Stopped);
 assert(concurrent_shutdown.live_allocations()==0);

 Engine::ResourceManager bounded_resources(memory_config);
 auto bounded_a = bounded_resources.create<TestResource>(1);
 auto bounded_b = bounded_resources.create<TestResource>(2);
 bool capacity_rejected = false;
 try { (void)bounded_resources.create<TestResource>(3); }
 catch (const Engine::AllocationError&) { capacity_rejected = true; }
 assert(capacity_rejected && bounded_resources.live_count() == 2);
 assert(bounded_resources.destroy(bounded_a));
 auto bounded_c = bounded_resources.create<TestResource>(3);
 assert(bounded_c && bounded_resources.live_count() == 2);
 assert(bounded_resources.destroy(bounded_b));
 assert(bounded_resources.destroy(bounded_c));
 Engine::ResourceManager resources;
 Engine::ResourceManager foreign_resources;
 auto h=resources.create<TestResource>(42);
 auto foreign_handle=foreign_resources.create<TestResource>(99);
 assert(h.index==foreign_handle.index && h.generation==foreign_handle.generation);
 assert(h.registry_id!=foreign_handle.registry_id);
 assert(!foreign_resources.get(h));
 assert(!resources.get(foreign_handle));
 assert(!foreign_resources.destroy(h));
 assert(!resources.destroy(foreign_handle));
 assert(resources.get(h)->value==42 && foreign_resources.get(foreign_handle)->value==99);
 auto pin=resources.get(h);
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

 std::atomic<bool> concurrent_ok{true};
 std::vector<std::thread> resource_workers;
 for(int worker=0;worker<6;++worker){
     resource_workers.emplace_back([&,worker]{
         for(int i=0;i<500;++i){
             auto handle=resources.create<TestResource>(worker*500+i);
             auto acquired=resources.acquire(handle);
             if(!acquired || acquired->value!=worker*500+i) concurrent_ok=false;
             auto weak_ref=resources.weak(handle);
             auto lease_ref=resources.lease(handle);
             if(!lease_ref || weak_ref.expired()) concurrent_ok=false;
             if(!resources.destroy(handle)) concurrent_ok=false;
             lease_ref.reset();
             acquired.reset();
             if(!weak_ref.expired()) concurrent_ok=false;
         }
     });
 }
 for(auto& worker:resource_workers) worker.join();
 assert(concurrent_ok && resources.live_count()==0);

 {
     Engine::ResourceManager teardown_manager;
     auto teardown_handle = teardown_manager.create<ReentrantResource>();
     auto teardown_pin = teardown_manager.get(teardown_handle);
     teardown_pin->owner = &teardown_manager;
     teardown_pin.reset();
     // ResourceManager teardown must destroy the slot's object while its
     // mutex is still alive; the destructor re-enters live_count().
 }

 Engine::ResourceManager reentrant_manager;
 auto reentrant_handle=reentrant_manager.create<ReentrantResource>();
 auto reentrant_pin=reentrant_manager.get(reentrant_handle);
 reentrant_pin->owner=&reentrant_manager;
 reentrant_pin.reset();
 assert(reentrant_manager.destroy(reentrant_handle));
 assert(reentrant_manager.live_count()==0);


 // PMR resource equality follows the underlying allocator identity, so wrappers sharing it may cross-deallocate.
 {
     Engine::HeapAllocator pmr_heap;
     Engine::BudgetAllocator pmr_budget(pmr_heap,1024);
     Engine::PmrMemoryResource pmr_a(pmr_budget),pmr_b(pmr_budget);
     assert(pmr_a.is_equal(pmr_b));
     void* shared_allocation=pmr_a.allocate(64,alignof(std::max_align_t));
     assert(shared_allocation&&pmr_budget.live_bytes()==64);
     pmr_b.deallocate(shared_allocation,64,alignof(std::max_align_t));
     assert(pmr_budget.live_bytes()==0);
     Engine::HeapAllocator other_pmr_heap;
     Engine::BudgetAllocator other_pmr_budget(other_pmr_heap,1024);
     Engine::PmrMemoryResource pmr_c(other_pmr_budget);
     assert(!pmr_a.is_equal(pmr_c));
 }
 // Default ResourceManager storage is backed by the shared EngineResourceGovernor domain.
 const auto default_before=Engine::ResourceManager::default_resource_snapshot();
 {
     Engine::ResourceManager governed_resources(8);
     const auto governed_handle=governed_resources.create<TestResource>(7001);
     const auto active=Engine::ResourceManager::default_resource_snapshot();
     assert(active.global_used>default_before.global_used);
     assert(active.categories.at("resource-registry").used>default_before.categories.at("resource-registry").used);
     assert(governed_resources.destroy(governed_handle));
 }
 const auto default_after=Engine::ResourceManager::default_resource_snapshot();
 assert(default_after.global_used==default_before.global_used);
 assert(default_after.categories.at("resource-registry").used==default_before.categories.at("resource-registry").used);

 // MemoryConfig supplies the PMR registry budget; a failed large allocation must not poison later small allocations.
 Engine::MemoryConfig constrained_config;constrained_config.global_budget=512;constrained_config.max_resource_count=1;
 Engine::ResourceManager constrained_resources(constrained_config);
 bool constrained_allocation_rejected=false;
 try{(void)constrained_resources.create<LargeResource>();}catch(const std::bad_alloc&){constrained_allocation_rejected=true;}
 assert(constrained_allocation_rejected&&constrained_resources.live_count()==0);
 const auto small_handle=constrained_resources.create<TestResource>(7002);
 assert(constrained_resources.destroy(small_handle));
 return 0;
}