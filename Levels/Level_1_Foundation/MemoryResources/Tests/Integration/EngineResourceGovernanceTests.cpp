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
static void stress(){Engine::MemoryManager memory(8u*1024u*1024u);assert(memory.set_category_limit("general",8u*1024u*1024u));std::atomic<std::uint64_t> completed{0};auto begin=std::chrono::steady_clock::now();std::vector<std::thread> workers;for(int w=0;w<8;++w)workers.emplace_back([&]{for(int i=0;i<25000;++i){const std::size_t bytes=32+(i%2048);void* p=memory.allocate(bytes,alignof(std::max_align_t));if(!p)continue;static_cast<std::byte*>(p)[0]=std::byte{0x5a};memory.deallocate(p);++completed;}});for(auto& w:workers)w.join();auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-begin).count();auto s=memory.resource_snapshot();assert(completed==200000&&memory.live_bytes()==0&&s.global_used==0);std::cout<<"allocations="<<completed<<" elapsed_ns="<<ns<<" peak_bytes="<<s.global_peak<<" rejected="<<s.total_rejections<<std::endl;}
static void recovery(){Engine::MemoryManager memory(128);assert(memory.set_category_limit("general",128));void* held=memory.allocate(128);assert(held);assert(memory.allocate(1)==nullptr);memory.deallocate(held);void* recovered=memory.allocate(128);assert(recovered);memory.deallocate(recovered);assert(memory.resource_snapshot().global_used==0);EngineResourceGovernor g(128);assert(g.set_category_limit("gpu",128));auto r=g.try_reserve("gpu",128);assert(r);assert(!g.set_global_limit(64));assert(!g.set_category_limit("gpu",64));r.reset();assert(g.set_global_limit(64));assert(g.set_category_limit("gpu",64));auto retry=g.try_reserve("gpu",64);assert(retry);}
static void security(){Engine::HeapAllocator heap;Engine::GuardedAllocator guarded(heap,4096);auto* damaged=static_cast<std::byte*>(guarded.allocate(32,32));assert(damaged);damaged[-1]=std::byte{0};assert(!guarded.validate()&&guarded.stats().buffer_underflows==1);guarded.deallocate(damaged);guarded.deallocate(damaged);assert(guarded.stats().double_frees==1);auto* freed=static_cast<std::byte*>(guarded.allocate(16));assert(freed);guarded.deallocate(freed);freed[0]=std::byte{0};assert(!guarded.validate()&&guarded.stats().use_after_free==1);guarded.drain_quarantine();EngineResourceGovernor g(std::numeric_limits<std::size_t>::max());assert(!g.set_category_limit("",100));assert(g.set_category_limit("bounded",std::numeric_limits<std::size_t>::max()));auto r=g.try_reserve("bounded",std::numeric_limits<std::size_t>::max());assert(r);assert(!g.try_reserve("bounded",1));auto s=g.snapshot();assert(s.global_used==std::numeric_limits<std::size_t>::max());assert(s.total_rejections==1);}
int main(int argc,char**argv){assert(argc==2);std::string m=argv[1];if(m=="unit")unit();else if(m=="integration")integration();else if(m=="concurrency")runConcurrencyTest();else if(m=="cross-category-concurrency")runCrossCategoryConcurrencyTest();else if(m=="stress")stress();else if(m=="recovery")recovery();else if(m=="security")security();else assert(false);std::cout<<"engine resource governance "<<m<<" passed"<<std::endl;}
