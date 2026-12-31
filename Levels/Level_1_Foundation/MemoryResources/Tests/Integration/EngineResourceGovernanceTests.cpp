#include "Engine/Memory/EngineResourceGovernor.hpp"
#include "Engine/Memory/MemoryManager.hpp"
#include "Engine/Runtime/Engine.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <iostream>
#include <limits>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
using Engine::EngineResourceGovernor;

class MemoryConsumerSubsystem final:public Engine::ISubsystem {
 Engine::MemoryManager* memory_{};void* allocation_{};
public:
 void bind_memory_manager(Engine::MemoryManager& memory)noexcept override{memory_=&memory;}
 std::string_view name()const noexcept override{return "memory-consumer";}
 Engine::Result<void> initialize()override{if(!memory_)return Engine::Result<void>::failure(Engine::ErrorCode::InvalidState,"Memory manager was not injected");allocation_=memory_->allocate(64);if(!allocation_)return Engine::Result<void>::failure(Engine::ErrorCode::Internal,"Governed allocation failed");return Engine::Result<void>::success();}
 void update(double)override{}
 void shutdown()noexcept override{if(memory_&&allocation_)memory_->deallocate(allocation_);allocation_=nullptr;}
};

static void setup(EngineResourceGovernor& g){assert(g.set_category_limit("textures",600));assert(g.set_category_limit("geometry",400));}
static void unit(){EngineResourceGovernor g(1000);setup(g);auto a=g.try_reserve("textures",400);assert(a&&a.bytes()==400);auto b=g.try_reserve("geometry",400);assert(b);assert(!g.try_reserve("textures",201));auto s=g.snapshot();assert(s.global_used==800&&s.global_peak==800);assert(s.categories.at("textures").used==400);a.reset();assert(g.snapshot().global_used==400);}
static void integration(){
 Engine::EngineRuntime runtime;
 auto consumer=std::make_unique<MemoryConsumerSubsystem>();
 assert(runtime.add_subsystem(std::move(consumer)));
 assert(runtime.initialize(1));
 assert(runtime.memory().resource_snapshot().global_used==64);
 runtime.shutdown();
 assert(runtime.memory().resource_snapshot().global_used==0);
 Engine::MemoryManager memory(1024);
 assert(memory.set_global_limit(2048));
 void* expanded=memory.allocate(1500,64);assert(expanded);memory.deallocate(expanded);
 assert(memory.set_global_limit(1024));
 assert(memory.set_category_limit("general",768));
 void* p=memory.allocate(700,64);assert(p&&memory.live_bytes()==700);auto leaks=memory.leaks();assert(leaks.size()==1&&leaks.front().second.bytes==700);
 assert(memory.resource_snapshot().global_used==700);
 int foreign=0;memory.deallocate(&foreign);assert(memory.resource_snapshot().global_used==700);
 assert(memory.allocate(100)==nullptr);
 memory.deallocate(p);memory.deallocate(p);assert(memory.live_bytes()==0&&memory.resource_snapshot().global_used==0);
 p=memory.allocate(768);assert(p);memory.deallocate(p);
 auto poolResult=memory.create_pool("frame",64,4);assert(poolResult);auto duplicatePool=memory.create_pool("frame",64,4);assert(!duplicatePool);
 assert(memory.resource_snapshot().categories.at("pool:frame").used==260);
 void* pooled=memory.allocate_from_pool("frame",32);assert(pooled);
 memory.deallocate_to_pool("frame",pooled);
 assert(memory.resource_snapshot().global_used==260);
 assert(memory.set_category_limit("textures",128));
 void* texture=memory.allocate("textures",128,64);assert(texture&&memory.live_bytes()==128);
 assert(memory.allocate("textures",1)==nullptr);
 assert(memory.resource_snapshot().categories.at("textures").used==128);
 assert(memory.live_allocations()==1&&memory.leaks().size()==1);
 memory.deallocate(texture);memory.deallocate(texture);
 assert(memory.resource_snapshot().categories.at("textures").used==0&&memory.live_bytes()==0);
}
static void runConcurrencyTest(){Engine::MemoryManager memory(1u<<20);assert(memory.set_category_limit("general",1u<<20));std::atomic<std::size_t> allocated{0};std::vector<std::thread> allocators;for(int i=0;i<8;++i)allocators.emplace_back([&]{for(int n=0;n<1000;++n){void* p=memory.allocate(32+(n%128),alignof(std::max_align_t));if(p){++allocated;memory.deallocate(p);}}});for(auto& t:allocators)t.join();assert(allocated==8000&&memory.live_bytes()==0&&memory.resource_snapshot().global_used==0);EngineResourceGovernor g(4096);assert(g.set_category_limit("stream",4096));std::atomic<std::size_t> admitted{0};std::vector<std::thread> workers;std::vector<EngineResourceGovernor::Reservation> held;std::mutex m;for(int i=0;i<8;++i)workers.emplace_back([&]{std::vector<EngineResourceGovernor::Reservation> local;for(int n=0;n<1000;++n){auto r=g.try_reserve("stream",1);if(r){++admitted;local.push_back(std::move(r));}}std::lock_guard l(m);for(auto& x:local)held.push_back(std::move(x));});for(auto& t:workers)t.join();assert(admitted==4096);auto s=g.snapshot();assert(s.global_used==4096&&s.global_peak==4096&&s.categories.at("stream").used==4096);held.clear();assert(g.snapshot().global_used==0);}
static void runCrossCategoryConcurrencyTest(){
 EngineResourceGovernor governor(4096);
 assert(governor.set_category_limit("textures",4096));
 assert(governor.set_category_limit("geometry",4096));
 std::atomic<std::size_t> texture_admitted{0};
 std::atomic<std::size_t> geometry_admitted{0};
 std::vector<EngineResourceGovernor::Reservation> held;
 std::mutex held_mutex;
 std::vector<std::thread> workers;
 for(int worker=0;worker<8;++worker){
  workers.emplace_back([&,worker]{
   const bool texture_worker=(worker%2)==0;
   const std::string_view category=texture_worker?"textures":"geometry";
   std::vector<EngineResourceGovernor::Reservation> local;
   for(int attempt=0;attempt<1200;++attempt){
    auto reservation=governor.try_reserve(category,1);
    if(!reservation) continue;
    if(texture_worker) ++texture_admitted; else ++geometry_admitted;
    local.push_back(std::move(reservation));
   }
   std::lock_guard lock(held_mutex);
   for(auto& reservation:local) held.push_back(std::move(reservation));
  });
 }
 for(auto& worker:workers) worker.join();
 const auto snapshot=governor.snapshot();
 assert(texture_admitted+geometry_admitted==4096);
 assert(snapshot.global_used==4096&&snapshot.global_peak==4096);
 assert(snapshot.active_reservations==4096);
 assert(snapshot.categories.at("textures").used==texture_admitted);
 assert(snapshot.categories.at("geometry").used==geometry_admitted);
 assert(snapshot.categories.at("textures").used<=snapshot.categories.at("textures").limit);
 assert(snapshot.categories.at("geometry").used<=snapshot.categories.at("geometry").limit);
 assert(snapshot.total_rejections>0);
 held.clear();
 const auto released=governor.snapshot();
 assert(released.global_used==0&&released.active_reservations==0);
 assert(released.categories.at("textures").used==0);
 assert(released.categories.at("geometry").used==0);
 auto texture_retry=governor.try_reserve("textures",1024);
 auto geometry_retry=governor.try_reserve("geometry",2048);
 assert(texture_retry&&geometry_retry);
 const auto retried=governor.snapshot();
 assert(retried.global_used==3072&&retried.active_reservations==2);
 assert(retried.categories.at("textures").used==1024);
 assert(retried.categories.at("geometry").used==2048);
 texture_retry.reset();
 geometry_retry.reset();
 assert(governor.snapshot().global_used==0);
}
static void runReservedQuotaRecoveryTest(){
 EngineResourceGovernor governor(1000);
 assert(governor.set_category_limit("general",1000));
 assert(governor.set_category_limit("critical",600));
 assert(!governor.set_category_reserved_quota("missing",100));
 assert(!governor.set_category_reserved_quota("critical",601));
 assert(governor.set_category_reserved_quota("critical",300));
 auto general=governor.try_reserve("general",700);
 assert(general&&general.bytes()==700);
 assert(!governor.try_reserve("general",1));
 auto protected_capacity=governor.try_reserve("critical",300);
 assert(protected_capacity&&protected_capacity.bytes()==300);
 auto full=governor.snapshot();
 assert(full.global_used==1000&&full.active_reservations==2);
 assert(full.categories.at("critical").reserved==300);
 assert(full.categories.at("critical").used==300);
 assert(full.categories.at("general").used==700);
 assert(!governor.set_category_reserved_quota("critical",400));
 assert(!governor.set_global_limit(999));
 protected_capacity.reset();
 general.reset();
 const auto empty=governor.snapshot();
 assert(empty.global_used==0&&empty.active_reservations==0);
 assert(governor.set_category_reserved_quota("critical",500));
 auto general_after_release=governor.try_reserve("general",500);
 assert(general_after_release);
 assert(!governor.try_reserve("general",1));
 auto critical_after_release=governor.try_reserve("critical",500);
 assert(critical_after_release);
 const auto recovered=governor.snapshot();
 assert(recovered.global_used==1000&&recovered.active_reservations==2);
 assert(recovered.categories.at("critical").reserved==500);
 assert(recovered.categories.at("critical").used==500);
 assert(recovered.categories.at("general").used==500);
 general_after_release.reset();
 critical_after_release.reset();
 assert(governor.snapshot().global_used==0);
}

static void runSnapshotConsistencyConcurrencyTest(){
 EngineResourceGovernor governor(8192);
 assert(governor.set_category_limit("textures",8192));
 assert(governor.set_category_limit("geometry",8192));
 assert(governor.set_category_limit("audio",8192));
 std::atomic<bool> workers_done{false};
 std::atomic<bool> invariant_failed{false};
 std::atomic<std::uint64_t> completed_cycles{0};
 std::thread observer([&]{
  do{
   const auto snapshot=governor.snapshot();
   std::size_t category_used=0;
   std::uint64_t category_active=0;
   for(const auto& [name,category]:snapshot.categories){
    (void)name;
    if(category.used>category.limit || category.reserved>category.limit ||
       category.active_reservations>category.reservations)
     invariant_failed.store(true,std::memory_order_relaxed);
    if(category.used>snapshot.global_limit-category_used)
     invariant_failed.store(true,std::memory_order_relaxed);
    else category_used+=category.used;
    category_active+=category.active_reservations;
   }
   if(snapshot.global_used>snapshot.global_limit ||
      category_used!=snapshot.global_used ||
      category_active!=snapshot.active_reservations)
    invariant_failed.store(true,std::memory_order_relaxed);
  }while(!workers_done.load(std::memory_order_acquire));
 });
 std::vector<std::thread> workers;
 for(int worker=0;worker<8;++worker){
  workers.emplace_back([&,worker]{
   const char* category=(worker%3==0)?"textures":((worker%3==1)?"geometry":"audio");
   for(int iteration=0;iteration<12000;++iteration){
    const std::size_t bytes=1u+static_cast<std::size_t>((worker*17+iteration)%48);
    auto reservation=governor.try_reserve(category,bytes);
    if(reservation){
     if(reservation.bytes()!=bytes || reservation.category()!=category)
      invariant_failed.store(true,std::memory_order_relaxed);
     if((iteration%4)==0) std::this_thread::yield();
     reservation.reset();
    }
    ++completed_cycles;
   }
  });
 }
 for(auto& worker:workers) worker.join();
 workers_done.store(true,std::memory_order_release);
 observer.join();
 const auto final_snapshot=governor.snapshot();
 assert(!invariant_failed.load(std::memory_order_relaxed));
 assert(completed_cycles==96000);
 assert(final_snapshot.global_used==0);
 assert(final_snapshot.active_reservations==0);
 for(const auto& [name,category]:final_snapshot.categories){
  (void)name;
  assert(category.used==0);
  assert(category.active_reservations==0);
 }
}

static void runConcurrentLimitMutationTest(){
 EngineResourceGovernor governor(1024);
 assert(governor.set_category_limit("textures",512));
 assert(governor.set_category_limit("geometry",512));
 assert(governor.set_category_limit("audio",512));
 assert(governor.set_category_reserved_quota("textures",64));
 assert(governor.set_category_reserved_quota("geometry",64));
 assert(governor.set_category_reserved_quota("audio",64));
 std::atomic<bool> workers_done{false};
 std::atomic<bool> mutation_failed{false};
 std::atomic<bool> snapshot_failed{false};
 std::atomic<std::uint64_t> attempts{0};
 std::thread mutator([&]{
  for(int i=0;i<12000;++i){
   const std::size_t global_limit=(i%2)==0?1024:768;
   const std::size_t category_limit=(i%2)==0?512:384;
   const std::size_t quota=(i%2)==0?64:32;
   if(!governor.set_global_limit(global_limit))
    mutation_failed.store(true,std::memory_order_relaxed);
   if(!governor.set_category_limit("textures",category_limit) ||
      !governor.set_category_limit("geometry",category_limit) ||
      !governor.set_category_limit("audio",category_limit))
    mutation_failed.store(true,std::memory_order_relaxed);
   if(!governor.set_category_reserved_quota("textures",quota) ||
      !governor.set_category_reserved_quota("geometry",quota) ||
      !governor.set_category_reserved_quota("audio",quota))
    mutation_failed.store(true,std::memory_order_relaxed);
  }
 });
 std::thread observer([&]{
  do{
   const auto snapshot=governor.snapshot();
   std::size_t total_used=0;
   std::uint64_t total_active=0;
   for(const auto& [name,category]:snapshot.categories){
    (void)name;
    if(category.used>category.limit || category.reserved>category.limit ||
       category.active_reservations>category.reservations)
     snapshot_failed.store(true,std::memory_order_relaxed);
    total_used+=category.used;
    total_active+=category.active_reservations;
   }
   if(snapshot.global_used>snapshot.global_limit ||
      total_used!=snapshot.global_used ||
      total_active!=snapshot.active_reservations)
    snapshot_failed.store(true,std::memory_order_relaxed);
  }while(!workers_done.load(std::memory_order_acquire));
 });
 std::vector<std::thread> workers;
 for(int worker=0;worker<8;++worker){
  workers.emplace_back([&,worker]{
   const char* category=(worker%3==0)?"textures":((worker%3==1)?"geometry":"audio");
   for(int i=0;i<12000;++i){
    const std::size_t bytes=1u+static_cast<std::size_t>((worker+i)%16);
    auto reservation=governor.try_reserve(category,bytes);
    if(reservation){
     if(reservation.bytes()!=bytes || reservation.category()!=category)
      snapshot_failed.store(true,std::memory_order_relaxed);
     if((i%5)==0) std::this_thread::yield();
     reservation.reset();
    }
    ++attempts;
   }
  });
 }
 for(auto& worker:workers) worker.join();
 mutator.join();
 workers_done.store(true,std::memory_order_release);
 observer.join();
 const auto final_snapshot=governor.snapshot();
 assert(!mutation_failed.load(std::memory_order_relaxed));
 assert(!snapshot_failed.load(std::memory_order_relaxed));
 assert(attempts==96000);
 assert(final_snapshot.global_used==0);
 assert(final_snapshot.active_reservations==0);
 assert(final_snapshot.global_limit==768);
 for(const auto& [name,category]:final_snapshot.categories){
  (void)name;
  assert(category.used==0);
  assert(category.active_reservations==0);
  assert(category.limit==384);
  assert(category.reserved==32);
 }
}
static void runReservationLifecycleTest(){
 EngineResourceGovernor governor(512);
 assert(governor.set_category_limit("textures",256));
 assert(governor.set_category_limit("geometry",256));
 auto first=governor.try_reserve("textures",64);
 auto second=governor.try_reserve("geometry",96);
 assert(first&&second);
 assert(governor.snapshot().global_used==160);
 EngineResourceGovernor::Reservation moved(std::move(first));
 assert(!first&&!first.bytes()&&first.category().empty());
 assert(moved&&moved.bytes()==64&&moved.category()=="textures");
 moved=std::move(second);
 auto after_assignment=governor.snapshot();
 assert(!second&&!second.bytes()&&second.category().empty());
 assert(moved&&moved.bytes()==96&&moved.category()=="geometry");
 assert(after_assignment.global_used==96);
 assert(after_assignment.active_reservations==1);
 moved=std::move(moved);
 assert(moved&&moved.bytes()==96&&moved.category()=="geometry");
 moved.reset();
 moved.reset();
 assert(!moved&&moved.bytes()==0&&moved.category().empty());
 const auto released=governor.snapshot();
 assert(released.global_used==0&&released.active_reservations==0);
 assert(released.categories.at("textures").reservations==1);
 assert(released.categories.at("textures").active_reservations==0);
 assert(released.categories.at("geometry").reservations==1);
 assert(released.categories.at("geometry").active_reservations==0);
 EngineResourceGovernor::Reservation outliving_governor;
 {
  EngineResourceGovernor short_lived(128);
  assert(short_lived.set_category_limit("transient",128));
  outliving_governor=short_lived.try_reserve("transient",128);
  assert(outliving_governor&&outliving_governor.bytes()==128);
 }
 assert(outliving_governor&&outliving_governor.category()=="transient");
 outliving_governor.reset();
 assert(!outliving_governor);
}
static void runRejectionAccountingTest(){
 EngineResourceGovernor governor(64);
 assert(governor.set_category_limit("small",32));
 assert(governor.set_category_limit("wide",100));
 assert(!governor.try_reserve("",1));
 assert(!governor.try_reserve("small",0));
 assert(!governor.try_reserve("unregistered",1));
 assert(!governor.try_reserve("small",33));
 auto full=governor.try_reserve("wide",64);
 assert(full&&full.bytes()==64);
 assert(!governor.try_reserve("wide",1));
 auto blocked=governor.snapshot();
 assert(blocked.global_used==64&&blocked.active_reservations==1);
 assert(blocked.total_rejections==5);
 assert(blocked.categories.at("small").rejections==2);
 assert(blocked.categories.at("wide").rejections==1);
 assert(blocked.categories.at("small").reservations==0);
 assert(blocked.categories.at("wide").reservations==1);
 full.reset();
 const auto recovered=governor.snapshot();
 assert(recovered.global_used==0&&recovered.active_reservations==0);
 assert(recovered.total_reservations==1&&recovered.total_rejections==5);
 assert(recovered.categories.at("wide").used==0);
 assert(recovered.categories.at("wide").active_reservations==0);
}
static void runProtectedQuotaBoundaryTest(){
 EngineResourceGovernor governor(100);
 assert(governor.set_category_limit("critical-a",100));
 assert(governor.set_category_limit("critical-b",100));
 assert(governor.set_category_limit("general",100));
 assert(governor.set_category_reserved_quota("critical-a",40));
 assert(governor.set_category_reserved_quota("critical-b",30));

 const auto configured=governor.snapshot();
 assert(configured.global_limit==100&&configured.global_used==0);
 assert(configured.categories.at("critical-a").reserved==40);
 assert(configured.categories.at("critical-b").reserved==30);
 assert(!governor.set_category_reserved_quota("critical-a",101));
 assert(!governor.set_category_reserved_quota("missing",1));
 const auto after_failed_mutations=governor.snapshot();
 assert(after_failed_mutations.global_limit==configured.global_limit);
 assert(after_failed_mutations.global_used==configured.global_used);
 assert(after_failed_mutations.categories.at("critical-a").reserved==40);
 assert(after_failed_mutations.categories.at("critical-b").reserved==30);

 // The general category cannot consume either category's protected share.
 assert(!governor.try_reserve("general",31));
 auto general=governor.try_reserve("general",30);
 assert(general&&general.bytes()==30);
 // Each protected category can still consume its own exact quota.
 auto critical_a=governor.try_reserve("critical-a",40);
 assert(critical_a&&critical_a.bytes()==40);
 auto critical_b=governor.try_reserve("critical-b",30);
 assert(critical_b&&critical_b.bytes()==30);
 auto saturated=governor.snapshot();
 assert(saturated.global_used==100&&saturated.active_reservations==3);
 assert(saturated.categories.at("general").used==30);
 assert(saturated.categories.at("critical-a").used==40);
 assert(saturated.categories.at("critical-b").used==30);
 assert(saturated.total_rejections==1);

 // Reducing A's quota below its current usage is valid: already-used bytes
 // are not unconsumed protected capacity. B's unconsumed quota remains protected.
 assert(governor.set_category_reserved_quota("critical-a",20));
 auto reduced=governor.snapshot();
 assert(reduced.categories.at("critical-a").used==40);
 assert(reduced.categories.at("critical-a").reserved==20);
 assert(reduced.categories.at("critical-b").reserved==30);

 general.reset();
 critical_a.reset();
 critical_b.reset();
 const auto recovered=governor.snapshot();
 assert(recovered.global_used==0&&recovered.active_reservations==0);
 // With A's quota reduced to 20 and B's retained at 30, general may use
 // exactly the remaining 50 bytes, but no more.
 auto exact_general=governor.try_reserve("general",50);
 assert(exact_general&&exact_general.bytes()==50);
 assert(!governor.try_reserve("general",1));
 auto exact_a=governor.try_reserve("critical-a",20);
 auto exact_b=governor.try_reserve("critical-b",30);
 assert(exact_a&&exact_b);
 const auto exact=governor.snapshot();
 assert(exact.global_used==100&&exact.active_reservations==3);
 assert(exact.categories.at("general").used==50);
 assert(exact.categories.at("critical-a").used==20);
 assert(exact.categories.at("critical-b").used==30);
 exact_general.reset();
 exact_a.reset();
 exact_b.reset();
 const auto final_state=governor.snapshot();
 assert(final_state.global_used==0&&final_state.active_reservations==0);
 assert(final_state.categories.at("general").used==0);
 assert(final_state.categories.at("critical-a").used==0);
 assert(final_state.categories.at("critical-b").used==0);
 assert(final_state.total_rejections==2);
}
static void runProtectedQuotaContentionTest(){
 EngineResourceGovernor governor(1000);
 assert(governor.set_category_limit("critical-a",1000));
 assert(governor.set_category_limit("critical-b",1000));
 assert(governor.set_category_limit("critical-c",1000));
 assert(governor.set_category_limit("general",1000));
 assert(governor.set_category_reserved_quota("critical-a",200));
 assert(governor.set_category_reserved_quota("critical-b",200));
 assert(governor.set_category_reserved_quota("critical-c",200));

 constexpr int rounds=64;
 for(int round=0;round<rounds;++round){
  std::atomic<int> ready{0};
  std::atomic<bool> start{false};
  std::vector<EngineResourceGovernor::Reservation> reservations(4);
  std::vector<std::thread> workers;
  workers.emplace_back([&]{
   ready.fetch_add(1,std::memory_order_release);
   while(!start.load(std::memory_order_acquire)) std::this_thread::yield();
   assert(!governor.try_reserve("general",401));
   reservations[0]=governor.try_reserve("general",400);
  });
  workers.emplace_back([&]{
   ready.fetch_add(1,std::memory_order_release);
   while(!start.load(std::memory_order_acquire)) std::this_thread::yield();
   reservations[1]=governor.try_reserve("critical-a",200);
  });
  workers.emplace_back([&]{
   ready.fetch_add(1,std::memory_order_release);
   while(!start.load(std::memory_order_acquire)) std::this_thread::yield();
   reservations[2]=governor.try_reserve("critical-b",200);
  });
  workers.emplace_back([&]{
   ready.fetch_add(1,std::memory_order_release);
   while(!start.load(std::memory_order_acquire)) std::this_thread::yield();
   reservations[3]=governor.try_reserve("critical-c",200);
  });
  while(ready.load(std::memory_order_acquire)!=4) std::this_thread::yield();
  start.store(true,std::memory_order_release);
  for(auto& worker:workers) worker.join();

  assert(reservations[0]&&reservations[0].bytes()==400);
  assert(reservations[1]&&reservations[1].bytes()==200);
  assert(reservations[2]&&reservations[2].bytes()==200);
  assert(reservations[3]&&reservations[3].bytes()==200);
  const auto full=governor.snapshot();
  assert(full.global_used==1000&&full.global_limit==1000);
  assert(full.active_reservations==4);
  assert(full.categories.at("general").used==400);
  assert(full.categories.at("critical-a").used==200);
  assert(full.categories.at("critical-b").used==200);
  assert(full.categories.at("critical-c").used==200);
  assert(full.total_rejections==static_cast<std::uint64_t>(round+1));
  assert(full.categories.at("general").rejections==static_cast<std::uint64_t>(round+1));

  for(auto& reservation:reservations) reservation.reset();
  const auto empty=governor.snapshot();
  assert(empty.global_used==0&&empty.active_reservations==0);
  assert(empty.categories.at("general").used==0);
  assert(empty.categories.at("critical-a").used==0);
  assert(empty.categories.at("critical-b").used==0);
  assert(empty.categories.at("critical-c").used==0);
 }
 const auto final_state=governor.snapshot();
 assert(final_state.total_reservations==static_cast<std::uint64_t>(rounds*4));
 assert(final_state.total_rejections==static_cast<std::uint64_t>(rounds));
 assert(final_state.active_reservations==0&&final_state.global_used==0);
 for(const auto* name:{"general","critical-a","critical-b","critical-c"}){
  const auto& category=final_state.categories.at(name);
  assert(category.reservations==static_cast<std::uint64_t>(rounds));
  assert(category.active_reservations==0&&category.used==0);
 }
}
static void runCategorizedAllocationContentionTest(){
 constexpr std::size_t workers_count=8;
 constexpr std::size_t allocations_per_worker=128;
 constexpr std::size_t allocation_bytes=64;
 constexpr std::size_t category_budget=4*allocations_per_worker*allocation_bytes;
 Engine::MemoryManager memory(2*category_budget);
 assert(memory.set_category_limit("textures",category_budget));
 assert(memory.set_category_limit("geometry",category_budget));
 std::vector<void*> allocations;
 allocations.reserve(workers_count*allocations_per_worker);
 std::mutex allocations_mutex;
 std::atomic<std::size_t> successful_workers{0};
 std::vector<std::thread> workers;
 for(std::size_t worker=0;worker<workers_count;++worker){
  workers.emplace_back([&,worker]{
   const std::string_view category=(worker%2)==0?"textures":"geometry";
   std::vector<void*> local;
   local.reserve(allocations_per_worker);
   for(std::size_t index=0;index<allocations_per_worker;++index){
    void* allocation=memory.allocate(category,allocation_bytes,64);
    if(allocation){
     assert(reinterpret_cast<std::uintptr_t>(allocation)%64==0);
     local.push_back(allocation);
    }
   }
   if(local.size()==allocations_per_worker) ++successful_workers;
   std::lock_guard lock(allocations_mutex);
   allocations.insert(allocations.end(),local.begin(),local.end());
  });
 }
 for(auto& worker:workers) worker.join();
 assert(successful_workers==workers_count);
 assert(allocations.size()==workers_count*allocations_per_worker);
 const auto saturated=memory.resource_snapshot();
 assert(memory.live_allocations()==workers_count*allocations_per_worker);
 assert(memory.live_bytes()==workers_count*allocations_per_worker*allocation_bytes);
 assert(saturated.global_limit==2*category_budget);
 assert(saturated.global_used==2*category_budget);
 assert(saturated.categories.at("textures").used==category_budget);
 assert(saturated.categories.at("geometry").used==category_budget);
 assert(saturated.active_reservations==workers_count*allocations_per_worker);

 std::atomic<std::size_t> released{0};
 workers.clear();
 for(std::size_t worker=0;worker<workers_count;++worker){
  workers.emplace_back([&,worker]{
   const std::size_t begin=worker*allocations_per_worker;
   for(std::size_t index=begin;index<begin+allocations_per_worker;++index){
    memory.deallocate(allocations[index]);
    ++released;
   }
  });
 }
 for(auto& worker:workers) worker.join();
 assert(released==workers_count*allocations_per_worker);
 const auto recovered=memory.resource_snapshot();
 assert(memory.live_allocations()==0&&memory.live_bytes()==0);
 assert(recovered.global_used==0&&recovered.active_reservations==0);
 assert(recovered.categories.at("textures").used==0);
 assert(recovered.categories.at("geometry").used==0);
 assert(recovered.categories.at("textures").active_reservations==0);
 assert(recovered.categories.at("geometry").active_reservations==0);
}
static void runConcurrentDiagnosticsAccountingTest(){
 constexpr std::size_t worker_count=8;
 constexpr std::size_t iterations=512;
 Engine::MemoryManager memory(4096);
 // Disabled diagnostics must not record latency samples.
 void* unmeasured=memory.allocate(32);
 assert(unmeasured);
 memory.deallocate(unmeasured);
 auto before=memory.diagnostics_snapshot();
 assert(before.allocation_latency.samples==0);
 assert(before.deallocation_latency.samples==0);

 memory.set_diagnostics_enabled(true);
 assert(memory.diagnostics_enabled());
 std::atomic<std::size_t> completed_allocations{0};
 std::atomic<bool> payload_corruption{false};
 std::vector<std::thread> workers;
 for(std::size_t worker=0;worker<worker_count;++worker){
  workers.emplace_back([&,worker]{
   for(std::size_t iteration=0;iteration<iterations;++iteration){
    const std::size_t bytes=32+((worker+iteration)%5)*16;
    void* allocation=memory.allocate(bytes,64);
    if(!allocation) continue;
    if(reinterpret_cast<std::uintptr_t>(allocation)%64!=0)
     payload_corruption.store(true,std::memory_order_relaxed);
    static_cast<std::byte*>(allocation)[0]=static_cast<std::byte>((worker+iteration)&0xff);
    memory.deallocate(allocation);
    ++completed_allocations;
   }
  });
 }
 for(auto& worker:workers) worker.join();
 assert(completed_allocations==worker_count*iterations);
 assert(memory.allocate(8192)==nullptr);
 const auto measured=memory.diagnostics_snapshot();
 assert(!payload_corruption.load(std::memory_order_relaxed));
 assert(measured.allocation_latency.samples==worker_count*iterations+1);
 assert(measured.deallocation_latency.samples==worker_count*iterations);
 assert(measured.allocation_failures>=1);
 assert(measured.live_allocations==0&&measured.live_bytes==0);
 assert(measured.resources.global_used==0);
 assert(measured.allocation_latency.p50_nanoseconds<=measured.allocation_latency.p95_nanoseconds);
 assert(measured.allocation_latency.p95_nanoseconds<=measured.allocation_latency.p99_nanoseconds);
 assert(measured.deallocation_latency.p50_nanoseconds<=measured.deallocation_latency.p95_nanoseconds);
 assert(measured.deallocation_latency.p95_nanoseconds<=measured.deallocation_latency.p99_nanoseconds);

 memory.set_diagnostics_enabled(false);
 assert(!memory.diagnostics_enabled());
 void* unmeasured_after_disable=memory.allocate(48);
 assert(unmeasured_after_disable);
 memory.deallocate(unmeasured_after_disable);
 const auto after_disable=memory.diagnostics_snapshot();
 assert(after_disable.allocation_latency.samples==measured.allocation_latency.samples);
 assert(after_disable.deallocation_latency.samples==measured.deallocation_latency.samples);
 assert(after_disable.live_allocations==0&&after_disable.live_bytes==0);
}
static void stress(){Engine::MemoryManager memory(8u*1024u*1024u);assert(memory.set_category_limit("general",8u*1024u*1024u));std::atomic<std::uint64_t> completed{0};auto begin=std::chrono::steady_clock::now();std::vector<std::thread> workers;for(int w=0;w<8;++w)workers.emplace_back([&]{for(int i=0;i<25000;++i){const std::size_t bytes=32+(i%2048);void* p=memory.allocate(bytes,alignof(std::max_align_t));if(!p)continue;static_cast<std::byte*>(p)[0]=std::byte{0x5a};memory.deallocate(p);++completed;}});for(auto& w:workers)w.join();auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-begin).count();auto s=memory.resource_snapshot();assert(completed==200000&&memory.live_bytes()==0&&s.global_used==0);std::cout<<"allocations="<<completed<<" elapsed_ns="<<ns<<" peak_bytes="<<s.global_peak<<" rejected="<<s.total_rejections<<std::endl;}
static void recovery(){Engine::MemoryManager memory(128);assert(memory.set_category_limit("general",128));void* held=memory.allocate(128);assert(held);assert(memory.allocate(1)==nullptr);memory.deallocate(held);void* recovered=memory.allocate(128);assert(recovered);memory.deallocate(recovered);assert(memory.resource_snapshot().global_used==0);EngineResourceGovernor g(128);assert(g.set_category_limit("gpu",128));auto r=g.try_reserve("gpu",128);assert(r);assert(!g.set_global_limit(64));assert(!g.set_category_limit("gpu",64));r.reset();assert(g.set_global_limit(64));assert(g.set_category_limit("gpu",64));auto retry=g.try_reserve("gpu",64);assert(retry);}
static void security(){Engine::HeapAllocator heap;Engine::GuardedAllocator guarded(heap,4096);auto* damaged=static_cast<std::byte*>(guarded.allocate(32,32));assert(damaged);damaged[-1]=std::byte{0};assert(!guarded.validate()&&guarded.stats().buffer_underflows==1);guarded.deallocate(damaged);guarded.deallocate(damaged);assert(guarded.stats().double_frees==1);auto* freed=static_cast<std::byte*>(guarded.allocate(16));assert(freed);guarded.deallocate(freed);freed[0]=std::byte{0};assert(!guarded.validate()&&guarded.stats().use_after_free==1);guarded.drain_quarantine();EngineResourceGovernor g(std::numeric_limits<std::size_t>::max());assert(!g.set_category_limit("",100));assert(g.set_category_limit("bounded",std::numeric_limits<std::size_t>::max()));auto r=g.try_reserve("bounded",std::numeric_limits<std::size_t>::max());assert(r);assert(!g.try_reserve("bounded",1));auto s=g.snapshot();assert(s.global_used==std::numeric_limits<std::size_t>::max());assert(s.total_rejections==1);}
int main(int argc,char**argv){assert(argc==2);std::string m=argv[1];if(m=="unit")unit();else if(m=="integration")integration();else if(m=="concurrency")runConcurrencyTest();else if(m=="cross-category-concurrency")runCrossCategoryConcurrencyTest();else if(m=="reserved-quota-recovery")runReservedQuotaRecoveryTest();else if(m=="snapshot-consistency-concurrency")runSnapshotConsistencyConcurrencyTest();else if(m=="concurrent-limit-mutation")runConcurrentLimitMutationTest();else if(m=="reservation-lifecycle")runReservationLifecycleTest();else if(m=="rejection-accounting")runRejectionAccountingTest();else if(m=="protected-quota-boundaries")runProtectedQuotaBoundaryTest();else if(m=="protected-quota-contention")runProtectedQuotaContentionTest();else if(m=="categorized-allocation-contention")runCategorizedAllocationContentionTest();else if(m=="concurrent-diagnostics-accounting")runConcurrentDiagnosticsAccountingTest();else if(m=="stress")stress();else if(m=="recovery")recovery();else if(m=="security")security();else assert(false);std::cout<<"engine resource governance "<<m<<" passed"<<std::endl;}
