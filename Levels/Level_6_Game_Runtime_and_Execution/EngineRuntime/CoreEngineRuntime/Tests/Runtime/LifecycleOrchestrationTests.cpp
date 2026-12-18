#include "Engine/Runtime/Engine.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <stdexcept>
#include <thread>
#include <vector>
struct Trace{std::mutex mutex;std::vector<std::string> values;void push(std::string v){std::lock_guard lock(mutex);values.push_back(std::move(v));}};
struct Probe final:Engine::ISubsystem{
 std::string id;Trace* trace{};std::atomic_int* updates{};bool fail_init{},fail_update{};
 Probe(std::string n,Trace* t=nullptr,std::atomic_int* u=nullptr,bool fi=false,bool fu=false):id(std::move(n)),trace(t),updates(u),fail_init(fi),fail_update(fu){}
 std::string_view name()const noexcept override{return id;}
 Engine::Result<void> initialize()override{if(trace)trace->push("init:"+id);if(fail_init)return Engine::Result<void>::failure(Engine::ErrorCode::Internal,"injected initialize failure");return Engine::Result<void>::success();}
 void update(double)override{if(trace)trace->push("update:"+id);if(updates)++*updates;if(fail_update)throw std::runtime_error("injected update failure");}
 void shutdown()noexcept override{if(trace)trace->push("stop:"+id);}
};
static std::unique_ptr<Probe> make_probe(const char* n,Trace* t=nullptr,std::atomic_int* u=nullptr,bool fi=false,bool fu=false){return std::make_unique<Probe>(n,t,u,fi,fu);}

struct LifecycleProbe final:Engine::ISubsystem{
 std::string id;Trace* trace{};std::atomic_bool* active{};bool fail_start{};
 LifecycleProbe(std::string n,Trace* t=nullptr,std::atomic_bool* a=nullptr,bool fs=false):id(std::move(n)),trace(t),active(a),fail_start(fs){}
 std::string_view name()const noexcept override{return id;}
 Engine::Result<void> initialize()override{if(trace)trace->push("init:"+id);return Engine::Result<void>::success();}
 Engine::Result<void> start()override{if(trace)trace->push("start:"+id);if(fail_start)return Engine::Result<void>::failure(Engine::ErrorCode::Internal,"injected start failure");if(active)*active=true;return Engine::Result<void>::success();}
 void update(double)override{if(active)assert(active->load());if(trace)trace->push("update:"+id);}
 void stop()noexcept override{if(active)*active=false;if(trace)trace->push("pause:"+id);}
 void shutdown()noexcept override{if(trace)trace->push("shutdown:"+id);}
};
int main(int argc,char** argv){
 const std::string mode=argc>1?argv[1]:"unit";

 if(mode=="lifecycle"){
  Trace t;Engine::EngineRuntime e;
  assert(e.add_subsystem(std::make_unique<LifecycleProbe>("first",&t)));
  assert(e.add_subsystem(std::make_unique<LifecycleProbe>("second",&t),{"first"}));
  assert(e.initialize(1));
  for(int cycle=0;cycle<3;++cycle){
   assert(e.start());assert(e.tick());assert(e.stop());
   assert(e.state()==Engine::EngineState::Paused);assert(!e.tick());
  }
  e.shutdown();assert(e.state()==Engine::EngineState::Stopped);e.shutdown();
  const std::vector<std::string> expected={"init:first","init:second",
   "start:first","start:second","update:first","update:second","pause:second","pause:first",
   "start:first","start:second","update:first","update:second","pause:second","pause:first",
   "start:first","start:second","update:first","update:second","pause:second","pause:first",
   "shutdown:second","shutdown:first"};
  assert(t.values==expected);
  Trace rollback;Engine::EngineRuntime failed;
  assert(failed.add_subsystem(std::make_unique<LifecycleProbe>("good",&rollback)));
  assert(failed.add_subsystem(std::make_unique<LifecycleProbe>("bad",&rollback,nullptr,true),{"good"}));
  assert(failed.initialize(1));assert(!failed.start());assert(failed.state()==Engine::EngineState::Initialized);
  assert((rollback.values==std::vector<std::string>{"init:good","init:bad","start:good","start:bad","pause:bad","pause:good"}));
  assert(!failed.start()); // failed subsystem remains a deterministic start failure
  failed.shutdown();assert(failed.state()==Engine::EngineState::Stopped);
  Engine::EngineRuntime never_started;never_started.shutdown();assert(never_started.state()==Engine::EngineState::Stopped);
  return 0;
 }
 if(mode=="pending-init-failure"){
  struct InitProbe final:Engine::ISubsystem{
   Engine::EngineRuntime* runtime;std::vector<int>* order;std::atomic_bool* task_started;std::atomic_bool* release;std::atomic_bool* failure_entered;bool fail;
   InitProbe(Engine::EngineRuntime* r,std::vector<int>* o,std::atomic_bool* started,std::atomic_bool* go,std::atomic_bool* failed,bool should_fail)
    :runtime(r),order(o),task_started(started),release(go),failure_entered(failed),fail(should_fail){}
   std::string_view name()const noexcept override{return fail?"failing":"initialized";}
   Engine::Result<void> initialize()override{
    if(fail){failure_entered->store(true,std::memory_order_release);return Engine::Result<void>::failure(Engine::ErrorCode::Internal,"injected initialization failure");}
    runtime->workers()->submit([this]{task_started->store(true,std::memory_order_release);while(!release->load(std::memory_order_acquire))std::this_thread::yield();order->push_back(1);});
    while(!task_started->load(std::memory_order_acquire))std::this_thread::yield();
    return Engine::Result<void>::success();
   }
   void update(double)override{}
   void shutdown()noexcept override{order->push_back(fail?3:2);}
  };
  Engine::EngineRuntime runtime;std::vector<int> order;order.reserve(3);
  std::atomic_bool task_started{},release{},failure_entered{};
  assert(runtime.add_subsystem(std::make_unique<InitProbe>(&runtime,&order,&task_started,&release,&failure_entered,false)));
  assert(runtime.add_subsystem(std::make_unique<InitProbe>(&runtime,&order,&task_started,&release,&failure_entered,true),{"initialized"}));
  std::thread releaser([&]{while(!failure_entered.load(std::memory_order_acquire))std::this_thread::yield();std::this_thread::sleep_for(std::chrono::milliseconds(10));release.store(true,std::memory_order_release);});
  auto result=runtime.initialize(1);releaser.join();
  assert(!result);assert(runtime.state()==Engine::EngineState::Failed);
  assert((order==std::vector<int>{1,3,2}));
  runtime.shutdown();assert(runtime.state()==Engine::EngineState::Stopped);
  return 0;
 }
 if(mode=="pending-shutdown"){
  struct ShutdownProbe final:Engine::ISubsystem{
   std::vector<int>* order;
   explicit ShutdownProbe(std::vector<int>* value):order(value){}
   std::string_view name()const noexcept override{return "pending-work-owner";}
   Engine::Result<void> initialize()override{return Engine::Result<void>::success();}
   void update(double)override{}
   void shutdown()noexcept override{order->push_back(3);}
  };
  Engine::EngineRuntime runtime;std::vector<int> order;order.reserve(3);std::atomic_bool entered{},release{},closing{};
  assert(runtime.add_subsystem(std::make_unique<ShutdownProbe>(&order)));
  assert(runtime.initialize(1));assert(runtime.start());
  auto first=runtime.workers()->submit([&]{entered.store(true,std::memory_order_release);while(!release.load(std::memory_order_acquire))std::this_thread::yield();order.push_back(1);});
  while(!entered.load(std::memory_order_acquire))std::this_thread::yield();
  auto second=runtime.workers()->submit([&]{order.push_back(2);});
  std::thread closer([&]{closing.store(true,std::memory_order_release);runtime.shutdown();});
  while(!closing.load(std::memory_order_acquire))std::this_thread::yield();
  std::this_thread::sleep_for(std::chrono::milliseconds(10));
  release.store(true,std::memory_order_release);
  closer.join();first.get();second.get();
  assert(runtime.state()==Engine::EngineState::Stopped);
  assert((order==std::vector<int>{1,2,3}));
  runtime.shutdown();
  return 0;
 }
 if(mode=="unit"){Trace t;Engine::EngineRuntime e;assert(e.add_subsystem(make_probe("render",&t),{"assets"}));assert(e.add_subsystem(make_probe("assets",&t)));assert(e.add_subsystem(make_probe("audio",&t),{"assets"}));assert(e.initialize(1));assert((t.values==std::vector<std::string>{"init:assets","init:render","init:audio"}));assert(e.start());assert(e.tick());assert((std::vector<std::string>(t.values.end()-3,t.values.end())==std::vector<std::string>{"update:assets","update:render","update:audio"}));e.shutdown();assert((std::vector<std::string>(t.values.end()-3,t.values.end())==std::vector<std::string>{"stop:audio","stop:render","stop:assets"}));assert(e.state()==Engine::EngineState::Stopped);e.shutdown();return 0;}
 if(mode=="integration"){Trace t;Engine::EngineRuntime e;assert(e.add_subsystem(make_probe("consumer",&t),{"provider"}));assert(e.add_subsystem(make_probe("provider",&t)));assert(e.initialize(2));assert(e.start());assert(e.tick());e.shutdown();assert((t.values==std::vector<std::string>{"init:provider","init:consumer","update:provider","update:consumer","stop:consumer","stop:provider"}));return 0;}
 if(mode=="recovery"){Trace t;Engine::EngineRuntime e;assert(e.add_subsystem(make_probe("first",&t)));assert(e.add_subsystem(make_probe("broken",&t,nullptr,true),{"first"}));assert(!e.initialize(1));assert(e.state()==Engine::EngineState::Failed);assert((t.values==std::vector<std::string>{"init:first","init:broken","stop:broken","stop:first"}));e.shutdown();assert(e.state()==Engine::EngineState::Stopped);std::atomic_int updates{};Engine::EngineRuntime cascade;assert(cascade.set_fault_isolation_policy(Engine::FaultIsolationPolicy::QuarantineSubsystem));assert(cascade.add_subsystem(make_probe("provider",nullptr,&updates,false,true)));assert(cascade.add_subsystem(make_probe("consumer",nullptr,&updates),{"provider"}));assert(cascade.initialize(1));assert(cascade.start());assert(cascade.tick());assert(updates==1);assert(cascade.subsystem_health()[0]==Engine::SubsystemHealth::Quarantined);assert(cascade.subsystem_health()[1]==Engine::SubsystemHealth::Quarantined);cascade.shutdown();return 0;}
 if(mode=="security"){Engine::EngineRuntime m;assert(m.add_subsystem(make_probe("a"),{"absent"}));assert(!m.initialize(1)&&m.state()==Engine::EngineState::Created);Engine::EngineRuntime c;assert(c.add_subsystem(make_probe("a"),{"b"}));assert(c.add_subsystem(make_probe("b"),{"a"}));assert(!c.initialize(1)&&c.state()==Engine::EngineState::Created);Engine::EngineRuntime d;assert(d.add_subsystem(make_probe("a")));assert(!d.add_subsystem(make_probe("a")));Engine::EngineRuntime x;assert(!x.add_subsystem(make_probe("a"),{"a"}));Engine::EngineRuntime locked;assert(locked.add_subsystem(make_probe("a")));assert(locked.initialize(1));assert(!locked.add_subsystem(make_probe("late")));locked.shutdown();return 0;}
 if(mode=="concurrency"){
  std::atomic_int done{};std::vector<std::thread> ts;
  for(int i=0;i<8;++i)ts.emplace_back([&]{Engine::EngineRuntime e;assert(e.add_subsystem(make_probe("base")));assert(e.add_subsystem(make_probe("child"),{"base"}));assert(e.initialize(1));assert(e.start());for(int j=0;j<100;++j)assert(e.tick());e.shutdown();++done;});
  for(auto& t:ts)t.join();assert(done==8);
  std::atomic_bool active{};std::atomic_bool finished{};std::atomic_int updates{};
  Engine::EngineRuntime shared;assert(shared.add_subsystem(std::make_unique<LifecycleProbe>("shared",nullptr,&active)));
  assert(shared.initialize(2));assert(shared.start());
  std::vector<std::thread> tickers;for(int i=0;i<4;++i)tickers.emplace_back([&]{while(!finished.load()){auto result=shared.tick();if(!result)break;++updates;}});
  std::this_thread::yield();shared.shutdown();finished=true;
  for(auto& thread:tickers)thread.join();
  const auto stable=updates.load();assert(shared.state()==Engine::EngineState::Stopped);assert(!shared.tick());assert(updates.load()==stable);assert(!active.load());
  return 0;
 }
 if(mode=="stress"){std::atomic_int updates{};Engine::EngineRuntime e;assert(e.add_subsystem(make_probe("base",nullptr,&updates)));assert(e.add_subsystem(make_probe("child",nullptr,&updates),{"base"}));assert(e.initialize(2));assert(e.start());auto begin=std::chrono::steady_clock::now();for(int i=0;i<100000;++i)assert(e.tick());auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-begin).count();assert(updates==200000);e.shutdown();std::cout<<"ticks,updates,elapsed_ns,ticks_per_second\n100000,"<<updates<<","<<ns<<","<<(ns?100000000000000.0/static_cast<double>(ns):0.0)<<"\n";return 0;}
 return 2;
}
