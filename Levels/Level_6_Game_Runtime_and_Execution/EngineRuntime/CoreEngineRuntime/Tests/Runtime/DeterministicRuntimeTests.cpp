#include "Engine/Runtime/Engine.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <thread>
#include <vector>
using namespace Engine;
struct DeterministicProbe final:ISubsystem{
 EngineRuntime* runtime;std::uint64_t state{0x123456789abcdef0ull};double observed_delta{};std::uint64_t calls{};
 explicit DeterministicProbe(EngineRuntime* r):runtime(r){}
 std::string_view name()const noexcept override{return "deterministic-probe";}
 Result<void> initialize()override{return Result<void>::success();}
 void update(double dt)override{observed_delta=dt;state^=runtime->random_u64();state=(state*6364136223846793005ull)+1442695040888963407ull;++calls;}
 void shutdown()noexcept override{}
};
std::uint64_t run(unsigned ticks,std::uint64_t seed,double* delta=nullptr){EngineRuntime e;assert(e.set_deterministic_execution(60,1,seed));auto p=std::make_unique<DeterministicProbe>(&e);auto raw=p.get();assert(e.add_subsystem(std::move(p)));assert(e.initialize(2)&&e.start());for(unsigned i=0;i<ticks;++i)assert(e.tick());assert(e.tick_count()==ticks);if(delta)*delta=raw->observed_delta;auto value=raw->state;e.shutdown();return value;}
void unit(){double dt{};auto a=run(1000,42,&dt),b=run(1000,42);assert(a==b);assert(dt==1.0/60.0);assert(run(1000,43)!=a);}
void integration(){EngineRuntime e;assert(e.set_deterministic_execution(30000,1001,987));assert(e.deterministic_mode());assert(e.simulation_delta()==static_cast<double>(1001)/30000);std::atomic<std::uint64_t> sum{};struct S final:ISubsystem{EngineRuntime*r;std::atomic<std::uint64_t>*s;S(EngineRuntime*x,std::atomic<std::uint64_t>*y):r(x),s(y){}std::string_view name()const noexcept override{return "rng-consumer";}Result<void> initialize()override{return Result<void>::success();}void update(double)override{s->fetch_xor(r->random_u64());}void shutdown()noexcept override{}};assert(e.add_subsystem(std::make_unique<S>(&e,&sum)));assert(e.initialize(1)&&e.start());for(int i=0;i<10;++i)assert(e.tick());assert(e.tick_count()==10);e.shutdown();}
void runConcurrencyTest(){std::atomic<int> done{};std::vector<std::thread> threads;for(int i=0;i<8;++i)threads.emplace_back([&,i]{auto a=run(5000,static_cast<std::uint64_t>(i+1));auto b=run(5000,static_cast<std::uint64_t>(i+1));assert(a==b);++done;});for(auto&t:threads)t.join();assert(done==8);}
void stress(){const auto start=std::chrono::steady_clock::now();auto a=run(200000,0xfeedbeef);auto b=run(200000,0xfeedbeef);assert(a==b);const auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();std::cout<<"ticks=400000 elapsed_ns="<<ns<<" digest="<<a<<"\n";}
void recovery(){EngineRuntime e;assert(e.set_deterministic_execution(120,1,77));struct F final:ISubsystem{std::string_view name()const noexcept override{return "intentional-failure";}Result<void> initialize()override{return Result<void>::success();}void update(double)override{throw 1;}void shutdown()noexcept override{}};assert(e.set_fault_isolation_policy(FaultIsolationPolicy::QuarantineSubsystem));assert(e.add_subsystem(std::make_unique<F>()));assert(e.initialize(1)&&e.start());assert(e.tick());assert(e.tick());assert(e.tick_count()==3&&e.subsystem_faults().size()==1);e.shutdown();}
void security(){EngineRuntime e;assert(!e.set_deterministic_execution(0,1,1));assert(!e.set_deterministic_execution(60,0,1));assert(e.set_deterministic_execution(60,1,1));assert(!e.set_deterministic_execution(30,1,2));assert(e.initialize(1));assert(e.start());for(int i=0;i<100;++i){const auto x=e.random_u64();(void)x;}assert(e.tick());e.shutdown();}
int main(int argc,char**argv){assert(argc==2);std::string m=argv[1];if(m=="unit")unit();else if(m=="integration")integration();else if(m=="concurrency")runConcurrencyTest();else if(m=="stress")stress();else if(m=="recovery")recovery();else if(m=="security")security();else assert(false);std::cout<<"deterministic runtime "<<m<<" passed\n";}
