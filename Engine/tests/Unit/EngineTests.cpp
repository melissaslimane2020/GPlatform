#include "Engine/Engine.hpp"
#include "Engine/Memory/PmrMemoryResource.hpp"
#include <cstdint>
#include <memory_resource>
#include <vector>
#include <cassert>
#include <chrono>
#include <atomic>
#include <filesystem>
#include <iostream>
#include <thread>
struct Notice{int value;};
struct Counter final:Engine::ISubsystem{int calls{};std::string_view name()const noexcept override{return "counter";}Engine::Result<void> initialize()override{return Engine::Result<void>::success();}void update(double)override{++calls;}void shutdown()noexcept override{}};
struct Plug final:Engine::IPlugin{std::string id;std::vector<std::string> deps;bool* loaded;Plug(std::string n,std::vector<std::string> d,bool* p):id(std::move(n)),deps(std::move(d)),loaded(p){}std::string_view name()const noexcept override{return id;}std::vector<std::string> dependencies()const override{return deps;}Engine::Result<void> on_load()override{*loaded=true;return Engine::Result<void>::success();}void on_unload()noexcept override{*loaded=false;}};
int main(){
 Engine::LinearArena arena(128);auto* p=arena.create<int>(123);assert(p&&*p==123);assert(arena.allocate(4096)==nullptr);
 Engine::MemoryManager memory;assert(memory.create_pool("objects",64,8));auto* pooled=memory.allocate_from_pool("objects",48);assert(pooled&&memory.pool("objects")->available()==7);memory.deallocate_to_pool("objects",pooled);assert(memory.pool("objects")->available()==8);auto* managed=memory.allocate(64);assert(managed&&memory.live_allocations()==1);memory.deallocate(managed);assert(memory.live_allocations()==0);
 Engine::HeapAllocator heap;Engine::TrackingAllocator tracked(heap);auto* mem=tracked.allocate(64,alignof(std::max_align_t));assert(mem&&tracked.live_allocations()==1&&tracked.live_bytes()==64);tracked.deallocate(mem);auto* observed=tracked.allocate(16);assert(observed&&tracked.leaks().size()==1&&tracked.peak_bytes()>=64);tracked.deallocate(observed);assert(tracked.leaks().empty());
 Engine::BudgetAllocator budget(heap,128);auto* budget_a=budget.allocate(80);assert(budget_a&&budget.live_bytes()==80&&budget.peak_bytes()==80);assert(!budget.allocate(64));assert(!budget.set_limit(64));budget.deallocate(budget_a);assert(budget.live_bytes()==0&&budget.set_limit(64));Engine::PmrMemoryResource resource(budget);{std::pmr::vector<int> values(&resource);for(int i=0;i<8;++i)values.push_back(i);assert(values.size()==8);}assert(budget.live_allocations()==0);
 Engine::GuardedAllocator guarded(heap,2048);auto* gp=guarded.allocate(48,64);assert(gp&&reinterpret_cast<std::uintptr_t>(gp)%64==0);guarded.deallocate(gp);assert(guarded.validate()&&guarded.stats().quarantined_allocations==1);guarded.drain_quarantine();assert(guarded.stats().quarantined_allocations==0);
 Engine::PoolAllocator pool(32,4);auto* block=pool.allocate(16,alignof(std::max_align_t));assert(block&&pool.available()==3);pool.deallocate(block);pool.deallocate(block);assert(pool.available()==4);
 Engine::EventBus bus;int seen=0;auto id=bus.subscribe<Notice>([&](const Notice& n){seen=n.value;});bus.publish(Notice{42});assert(seen==42);assert(bus.unsubscribe<Notice>(id));
 Engine::ThreadPool workers(3);std::atomic_int count{};std::vector<std::future<void>> jobs;for(int i=0;i<90;++i)jobs.push_back(workers.submit([&]{++count;}));for(auto& f:jobs)f.get();assert(count==90);
 Engine::TaskGraph graph;std::atomic_int attempts{};assert(graph.add("prepare",{},[&](){if(++attempts==1)return Engine::Result<void>::failure(Engine::ErrorCode::Internal,"retry");return Engine::Result<void>::success();},Engine::TaskGraphOptions{5,1,std::chrono::milliseconds{0}}));assert(graph.add("finish",{"prepare"},[]{return Engine::Result<void>::success();}));auto outcomes=graph.execute(workers);assert(outcomes&&outcomes.value().at("prepare").attempts==2&&outcomes.value().at("finish").status==Engine::TaskStatus::Succeeded);
 Engine::TaskScheduler scheduler(1);std::atomic_bool scheduled{};auto scheduled_task=scheduler.schedule([&](Engine::CancellationToken token){if(!token.stop_requested())scheduled.store(true,std::memory_order_release);});scheduled_task.first.get();assert(scheduled.load(std::memory_order_acquire));scheduler.shutdown();
 Engine::AsyncEventQueue queue(16,Engine::BackpressurePolicy::Block);std::atomic_int delivered{};assert(queue.start());for(int i=0;i<50;++i)assert(queue.post([&]{++delivered;}));queue.stop();assert(delivered==50);
 auto cfg=Engine::ConfigStore::parse("width=1920\nfullscreen=false\nlabel=hello\\nworld\n");assert(cfg&&cfg.value().get_integer("width").value()==1920);assert(!cfg.value().get_boolean("width"));assert(cfg.value().get_string("label").value()=="hello\nworld");
 Engine::LayeredConfig layered;auto base=Engine::ConfigStore::parse("quality=low\n");layered.push_layer(std::move(base.value()));assert(layered.set_runtime("quality","high"));assert(layered.get_string("quality").value()=="high");Engine::NativeFileSystem fs;auto path=std::filesystem::temp_directory_path()/"engine-layered-config.ini";assert(layered.save_user(fs,path));Engine::LayeredConfig restored;assert(restored.load_user(fs,path));assert(restored.get_string("quality").value()=="high");std::filesystem::remove(path);
 Engine::SchemaRegistry schemas;assert(schemas.register_schema("sample",2));assert(schemas.register_migration("sample",1,[](std::span<const std::byte> old){std::vector<std::byte> n(old.begin(),old.end());n.push_back(std::byte{0x2a});return Engine::Result<std::vector<std::byte>>::success(std::move(n));}));Engine::VersionedPayload payload{"sample",1,{std::byte{0x01}}};auto encoded=Engine::VersionedArchive::encode(payload);auto decoded=Engine::VersionedArchive::decode(encoded,schemas);assert(decoded&&decoded.value().version==2&&decoded.value().payload.size()==2);
 Engine::Profiler profiler;{Engine::ProfileScope scope(profiler,"unit");}assert(profiler.snapshot().at("unit").calls==1);Engine::Metrics metrics;metrics.increment("jobs",3);assert(metrics.value("jobs")==3);Engine::TraceRecorder traces;{Engine::TraceScope scope(traces,"span");}assert(traces.snapshot().size()==1&&!traces.to_chrome_trace_json().empty());
 bool a=false,b=false;Engine::PluginRegistry plugins;assert(plugins.load(std::make_unique<Plug>("base",std::vector<std::string>{},&a)));assert(plugins.load(std::make_unique<Plug>("dependent",std::vector<std::string>{"base"},&b)));assert(!plugins.unload("base"));assert(plugins.unload("dependent"));assert(plugins.unload("base"));assert(!a&&!b);
 Engine::EngineRuntime runtime;auto counter=std::make_unique<Counter>();auto* raw=counter.get();assert(runtime.add_subsystem(std::move(counter)));assert(runtime.initialize(2));assert(runtime.start());assert(runtime.tick());assert(raw->calls==1);runtime.shutdown();assert(runtime.state()==Engine::EngineState::Stopped);
 Engine::FixedStepper stepper(60.0);assert(stepper.advance(1.0/30.0)==2);assert(!Engine::PlatformInfo::name().empty());
 workers.shutdown();std::cout<<"Engine unit tests passed\n";
}
