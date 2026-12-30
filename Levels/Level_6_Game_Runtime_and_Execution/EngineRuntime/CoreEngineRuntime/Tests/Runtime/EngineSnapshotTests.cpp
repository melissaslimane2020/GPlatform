#include "Engine/Runtime/Engine.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
#include <vector>
using namespace Engine;
struct Stateful final:ISubsystem{
 std::uint64_t value{};std::string id;bool fail_apply{};
 explicit Stateful(std::uint64_t v=0,std::string n="stateful"):value(v),id(std::move(n)){}
 std::string_view name()const noexcept override{return id;}
 Result<void> initialize()override{return Result<void>::success();}
 void update(double)override{++value;}
 void shutdown()noexcept override{}
 Result<Serialization::Value> capture_state()const override{return Result<Serialization::Value>::success(Serialization::Value{value});}
 Result<void> validate_restore_state(const Serialization::Value& v)const override{
  if(!std::get_if<std::uint64_t>(&v.data))return Result<void>::failure(ErrorCode::CorruptData,"Expected unsigned subsystem state");
  return Result<void>::success();
 }
 Result<void> restore_state(const Serialization::Value& v)override{
  auto valid=validate_restore_state(v);if(!valid)return valid;
  if(fail_apply){fail_apply=false;value=999;return Result<void>::failure(ErrorCode::Internal,"Injected restore application failure");}
  value=std::get<std::uint64_t>(v.data);return Result<void>::success();
 }
};
static std::filesystem::path path_for(const char* suffix){return std::filesystem::temp_directory_path()/(std::string("gplatform_snapshot_")+suffix+"_"+std::to_string(std::hash<std::thread::id>{}(std::this_thread::get_id()))+".journal");}
static std::unique_ptr<EngineRuntime> make_runtime(std::uint64_t initial,Stateful*& raw){auto e=std::make_unique<EngineRuntime>();auto p=std::make_unique<Stateful>(initial);raw=p.get();assert(e->add_subsystem(std::move(p)));assert(e->initialize(1));return e;}
void unit(){
 EngineRuntimeSnapshot s;s.tick_count=99;s.deterministic=true;s.tick_rate_numerator=60;s.tick_rate_denominator=1;s.rng_state=123;
 s.subsystems.push_back({"stateful",SubsystemHealth::Initialized,Serialization::Value{std::uint64_t(77)}});
 auto bytes=EngineSnapshotCodec::encode(s);assert(bytes);auto decoded=EngineSnapshotCodec::decode(bytes.value());assert(decoded);
 assert(decoded.value().tick_count==99&&decoded.value().rng_state==123&&decoded.value().subsystems.size()==1);
 assert(std::get<std::uint64_t>(decoded.value().subsystems[0].state.data)==77);
}
void integration(){
 Stateful* source{};auto original=make_runtime(10,source);assert(original->start());for(int i=0;i<25;++i)assert(original->tick());
 assert(!original->set_fault_isolation_policy(FaultIsolationPolicy::FailFast));
 auto snapshot=original->capture_snapshot();assert(snapshot);assert(source->value==35);
 const auto path=path_for("integration");std::filesystem::remove(path);
 assert(EngineSnapshotStore::save(path,snapshot.value()));auto loaded=EngineSnapshotStore::load(path);assert(loaded);
 Stateful* target{};auto restored=make_runtime(0,target);assert(restored->restore_snapshot(loaded.value()));
 assert(restored->tick_count()==25&&target->value==35);assert(restored->start());assert(restored->tick());assert(target->value==36);
 original->shutdown();restored->shutdown();std::filesystem::remove(path);
}
void runConcurrencyTest(){
 std::atomic<int> completed{};std::vector<std::thread> threads;
 for(int i=0;i<8;++i)threads.emplace_back([&,i]{Stateful* p{};auto e=make_runtime(static_cast<std::uint64_t>(i),p);assert(e->start());for(int n=0;n<500;++n)assert(e->tick());auto s=e->capture_snapshot();assert(s&&s.value().tick_count==500);auto b=EngineSnapshotCodec::encode(s.value());assert(b&&EngineSnapshotCodec::decode(b.value()));++completed;e->shutdown();});
 for(auto& t:threads)t.join();assert(completed==8);
 Stateful* p{};auto shared=make_runtime(0,p);assert(shared->start());std::atomic<bool> ticking{true};
 std::thread writer([&]{for(int n=0;n<2000;++n)assert(shared->tick());ticking=false;});
 std::thread reader([&]{while(ticking){auto s=shared->capture_snapshot();assert(s);assert(s.value().subsystems.size()==1);assert(s.value().tick_count<=2000);}});
 writer.join();reader.join();assert(shared->tick_count()==2000);shared->shutdown();
}
void stress(){
 Stateful* p{};auto e=make_runtime(0,p);assert(e->start());const auto start=std::chrono::steady_clock::now();
 for(int n=0;n<10000;++n)assert(e->tick());auto s=e->capture_snapshot();assert(s&&s.value().tick_count==10000);
 auto b=EngineSnapshotCodec::encode(s.value());assert(b);auto d=EngineSnapshotCodec::decode(b.value());assert(d);
 const auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();
 std::cout<<"snapshots=1 ticks=10000 bytes="<<b.value().size()<<" elapsed_ns="<<ns<<"\n";e->shutdown();
}
void recovery(){
 const auto path=path_for("recovery");std::filesystem::remove(path);
 EngineRuntimeSnapshot s;s.subsystems.push_back({"stateful",SubsystemHealth::Initialized,Serialization::Value{std::uint64_t(9)}});
 assert(EngineSnapshotStore::save(path,s));
 {std::ofstream f(path,std::ios::binary|std::ios::app);f.write("GCR",3);}
 auto loaded=EngineSnapshotStore::load(path);assert(loaded&&loaded.value().subsystems.size()==1);std::filesystem::remove(path);
 EngineRuntime source;auto a=std::make_unique<Stateful>(5,"a");auto b=std::make_unique<Stateful>(6,"b");
 assert(source.add_subsystem(std::move(a)));assert(source.add_subsystem(std::move(b)));assert(source.initialize());assert(source.start());assert(source.tick());
 auto snap=source.capture_snapshot();assert(snap);
 EngineRuntime target;auto ta=std::make_unique<Stateful>(100,"a");auto tb=std::make_unique<Stateful>(200,"b");tb->fail_apply=true;auto raw_a=ta.get();auto raw_b=tb.get();
 assert(target.add_subsystem(std::move(ta)));assert(target.add_subsystem(std::move(tb)));assert(target.initialize());
 assert(!target.restore_snapshot(snap.value()));assert(raw_a->value==100);assert(raw_b->value==200);source.shutdown();target.shutdown();
}
void security(){
 EngineRuntimeSnapshot s;s.subsystems.push_back({"stateful",SubsystemHealth::Initialized,Serialization::Value{std::uint64_t(1)}});
 auto bytes=EngineSnapshotCodec::encode(s);assert(bytes);auto truncated=bytes.value();truncated.pop_back();assert(!EngineSnapshotCodec::decode(truncated));
 auto future=s;future.version=EngineRuntimeSnapshot::CurrentVersion+1;assert(!EngineSnapshotCodec::encode(future));
 Stateful* p{};auto e=make_runtime(0,p);auto mismatch=s;mismatch.subsystems[0].name="attacker";assert(!e->restore_snapshot(mismatch));e->shutdown();
}
int main(int argc,char**argv){assert(argc==2);std::string m=argv[1];if(m=="unit")unit();else if(m=="integration")integration();else if(m=="concurrency")runConcurrencyTest();else if(m=="stress")stress();else if(m=="recovery")recovery();else if(m=="security")security();else assert(false);std::cout<<"engine snapshot "<<m<<" passed\n";}
