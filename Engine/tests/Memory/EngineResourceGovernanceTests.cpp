#include "Engine/Memory/EngineResourceGovernor.hpp"
#include "Engine/Memory/MemoryManager.hpp"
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
static void setup(EngineResourceGovernor& g){assert(g.set_category_limit("textures",600));assert(g.set_category_limit("geometry",400));}
static void unit(){EngineResourceGovernor g(1000);setup(g);auto a=g.try_reserve("textures",400);assert(a&&a.bytes()==400);auto b=g.try_reserve("geometry",400);assert(b);assert(!g.try_reserve("textures",201));auto s=g.snapshot();assert(s.global_used==800&&s.global_peak==800);assert(s.categories.at("textures").used==400);a.reset();assert(g.snapshot().global_used==400);}
static void integration(){
 Engine::MemoryManager memory(1024);
 assert(memory.set_category_limit("general",768));
 void* p=memory.allocate(700,64);assert(p&&memory.live_bytes()==700);
 assert(memory.resource_snapshot().global_used==700);
 assert(memory.allocate(100)==nullptr);
 memory.deallocate(p);assert(memory.live_bytes()==0&&memory.resource_snapshot().global_used==0);
 p=memory.allocate(768);assert(p);memory.deallocate(p);
 auto poolResult=memory.create_pool("frame",64,4);assert(poolResult);
 assert(memory.resource_snapshot().categories.at("pool:frame").used==256);
 void* pooled=memory.allocate_from_pool("frame",32);assert(pooled);
 memory.deallocate_to_pool("frame",pooled);
 assert(memory.resource_snapshot().global_used==256);
}
static void concurrency(){EngineResourceGovernor g(4096);assert(g.set_category_limit("stream",4096));std::atomic<std::size_t> admitted{0};std::vector<std::thread> workers;std::vector<EngineResourceGovernor::Reservation> held;std::mutex m;for(int i=0;i<8;++i)workers.emplace_back([&]{std::vector<EngineResourceGovernor::Reservation> local;for(int n=0;n<1000;++n){auto r=g.try_reserve("stream",1);if(r){++admitted;local.push_back(std::move(r));}}std::lock_guard l(m);for(auto& x:local)held.push_back(std::move(x));});for(auto& t:workers)t.join();assert(admitted==4096);auto s=g.snapshot();assert(s.global_used==4096&&s.global_peak==4096&&s.categories.at("stream").used==4096);held.clear();assert(g.snapshot().global_used==0);}
static void stress(){EngineResourceGovernor g(1u<<20);assert(g.set_category_limit("cache",1u<<20));auto begin=std::chrono::steady_clock::now();std::uint64_t accepted=0;for(int i=0;i<200000;++i){auto r=g.try_reserve("cache",64);if(r)++accepted;}auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-begin).count();auto s=g.snapshot();std::cout<<"requests=200000 accepted="<<accepted<<" elapsed_ns="<<ns<<" peak_bytes="<<s.global_peak<<" rejections="<<s.total_rejections<<std::endl;}
static void recovery(){EngineResourceGovernor g(128);assert(g.set_category_limit("gpu",128));auto r=g.try_reserve("gpu",128);assert(r);assert(!g.set_global_limit(64));assert(!g.set_category_limit("gpu",64));r.reset();assert(g.set_global_limit(64));assert(g.set_category_limit("gpu",64));auto retry=g.try_reserve("gpu",64);assert(retry);}
static void security(){EngineResourceGovernor g(std::numeric_limits<std::size_t>::max());assert(!g.set_category_limit("",100));assert(g.set_category_limit("bounded",std::numeric_limits<std::size_t>::max()));auto r=g.try_reserve("bounded",std::numeric_limits<std::size_t>::max());assert(r);assert(!g.try_reserve("bounded",1));auto s=g.snapshot();assert(s.global_used==std::numeric_limits<std::size_t>::max());assert(s.total_rejections==1);}
int main(int argc,char**argv){assert(argc==2);std::string m=argv[1];if(m=="unit")unit();else if(m=="integration")integration();else if(m=="concurrency")concurrency();else if(m=="stress")stress();else if(m=="recovery")recovery();else if(m=="security")security();else assert(false);std::cout<<"engine resource governance "<<m<<" passed"<<std::endl;}
