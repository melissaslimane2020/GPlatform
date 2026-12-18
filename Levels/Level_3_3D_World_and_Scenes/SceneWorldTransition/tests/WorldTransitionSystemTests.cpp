#include "GPlatform/Scene/WorldTransitionSystem.hpp"
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <vector>
#include <thread>
namespace {
using namespace GPlatform::Scene;
struct Counter { int value=0; };
void Require(bool ok,const char* message){if(!ok) throw std::runtime_error(message);}
void TestResidentStateAndLifecycleTransition(){
 GPlatform::Core::EventBus events; std::vector<WorldTransitionEvent> emitted;
 events.Subscribe<WorldTransitionEvent>([&](const auto& e){emitted.push_back(e);});
 MultiWorldManager worlds(&events);
 Require(worlds.CreateWorld("overworld","Overworld")&&worlds.CreateWorld("dungeon","Dungeon"),"world creation failed");
 Require(worlds.InitializeWorld("overworld")&&worlds.InitializeWorld("dungeon"),"world initialization failed");
 auto* source=worlds.GetWorld("overworld"); auto player=source->CreateEntity("Player"); source->AddComponent<Counter>(player,Counter{73});
 auto* target=worlds.GetWorld("dungeon"); auto chest=target->CreateEntity("Chest"); target->AddComponent<Counter>(chest,Counter{9});
 Require(worlds.StartWorld("overworld")&&worlds.PauseWorld("dungeon"),"world lifecycle setup failed");
 WorldTransitionSystem transition(worlds,&events); auto result=transition.TransitionToWorld("dungeon");
 Require(result.success&&worlds.ActiveWorldId()=="dungeon","target did not activate");
 Require(worlds.GetLifecycle("overworld")->State()==WorldLifecycleState::Paused,"outgoing world was not paused");
 Require(worlds.GetLifecycle("dungeon")->State()==WorldLifecycleState::Running,"paused target was not resumed");
 auto* preserved=worlds.GetWorld("overworld")->GetComponent<Counter>(player);
 Require(preserved&&preserved->value==73&&worlds.GetWorld("overworld")->FindEntity(player),"outgoing ECS state was lost");
 Require(result.preservedEntities==1&&!emitted.empty()&&emitted.back().phase==WorldTransitionPhase::Completed,"transition result/event incorrect");
 Require(worlds.DestroyAll(),"cleanup failed");
}
void TestInvalidTargetIsNonDestructive(){
 MultiWorldManager worlds; Require(worlds.CreateWorld("main","Main")&&worlds.InitializeWorld("main")&&worlds.StartWorld("main"),"setup failed");
 WorldTransitionSystem transition(worlds); auto result=transition.TransitionToWorld("missing");
 Require(!result.success&&!result.error.empty()&&worlds.ActiveWorldId()=="main","invalid target changed active world");
 Require(worlds.GetLifecycle("main")->State()==WorldLifecycleState::Running,"invalid target changed outgoing lifecycle");
 Require(worlds.DestroyAll(),"cleanup failed");
}
void TestFailedTargetInitializationCanBeRecovered(){
 MultiWorldManager worlds; Require(worlds.CreateWorld("source","Source")&&worlds.CreateWorld("target","Target"),"create failed");
 Require(worlds.InitializeWorld("source")&&worlds.StartWorld("source"),"source setup failed");
 int attempts=0; auto* lifecycle=worlds.GetLifecycle("target");
 Require(lifecycle&&lifecycle->AddInitializer([&](World&,std::string& error){
  if(attempts++==0){error="injected one-shot initialization failure";return false;} return true;
 }),"could not install failure injector");
 WorldTransitionSystem transition(worlds);
 auto failed=transition.TransitionToWorld("target");
 Require(!failed.success&&worlds.ActiveWorldId()=="source","failed initialization changed active world");
 Require(worlds.GetLifecycle("source")->State()==WorldLifecycleState::Running,"failed target initialization disturbed outgoing lifecycle");
 Require(worlds.GetLifecycle("target")->State()==WorldLifecycleState::Failed,"injected initialization failure was not observable");
 std::string resetError;
 Require(worlds.ResetWorld("target",&resetError),"target lifecycle could not be recovered after initialization failure");
 Require(worlds.GetLifecycle("target")->State()==WorldLifecycleState::Ready,"recovered target is not Ready");
 auto recovered=transition.TransitionToWorld("target");
 Require(recovered.success&&worlds.ActiveWorldId()=="target","transition did not recover after target reset");
 Require(worlds.GetLifecycle("source")->State()==WorldLifecycleState::Paused,"recovered transition did not pause outgoing world");
 Require(worlds.DestroyAll(),"cleanup failed");
}
void TestConcurrentTransitionIsRejectedWithoutInterference(){
 GPlatform::Core::EventBus events; MultiWorldManager worlds(&events);
 Require(worlds.CreateWorld("source","Source")&&worlds.CreateWorld("target","Target"),"create failed");
 Require(worlds.InitializeWorld("source")&&worlds.InitializeWorld("target")&&worlds.StartWorld("source"),"setup failed");
 WorldTransitionSystem transition(worlds);
 WorldTransitionResult competing; std::thread contender; bool attempted=false;
 events.Subscribe<WorldTransitionEvent>([&](const auto& event){
  if(event.phase==WorldTransitionPhase::Preparing&&!attempted){
   attempted=true;
   contender=std::thread([&]{competing=transition.TransitionToWorld("target");});
   contender.join();
  }
 });
 auto primary=transition.TransitionToWorld("target");
 Require(primary.success&&worlds.ActiveWorldId()=="target","primary transition failed after competing request");
 Require(attempted&&!competing.success&&competing.error.find("already executing")!=std::string::npos,
  "concurrent transition was not deterministically rejected");
 Require(worlds.GetLifecycle("source")->State()==WorldLifecycleState::Paused,"competing request disturbed outgoing lifecycle");
 Require(worlds.DestroyAll(),"cleanup failed");
}
void TestSnapshotBeforeSwitch(){
 MultiWorldManager worlds; Require(worlds.CreateWorld("source","Source")&&worlds.CreateWorld("destination","Destination"),"create failed");
 Require(worlds.InitializeWorld("source")&&worlds.InitializeWorld("destination"),"initialize failed");
 auto id=worlds.GetWorld("source")->CreateEntity("SavedEntity");
 worlds.GetWorld("source")->AddComponent<TransformComponent>(id,TransformComponent{});
 Require(worlds.StartWorld("source"),"start failed");
 auto path=std::filesystem::temp_directory_path()/"GPlatform.WorldTransition.snapshot.gscene"; std::error_code ignored; std::filesystem::remove(path,ignored);
 WorldTransitionOptions options; options.outgoingSnapshot=path; WorldTransitionSystem transition(worlds);
 auto result=transition.TransitionToWorld("destination",options);
 Require(result.success&&result.snapshot==path&&std::filesystem::exists(path),"snapshot not committed");
 World restored; WorldPersistenceSystem persistence; auto loaded=persistence.Load(restored,path);
 Require(loaded.success&&restored.FindEntity(id),"snapshot did not preserve entity");
 std::filesystem::remove(path,ignored); Require(worlds.DestroyAll(),"cleanup failed");
}
}
int main(){try{TestResidentStateAndLifecycleTransition();std::cout<<"PASS resident ECS state and lifecycle transition\n";
TestInvalidTargetIsNonDestructive();std::cout<<"PASS invalid target rollback\n";
TestFailedTargetInitializationCanBeRecovered();std::cout<<"PASS failed target initialization recovery\n";
TestConcurrentTransitionIsRejectedWithoutInterference();std::cout<<"PASS concurrent transition rejection\n";
TestSnapshotBeforeSwitch();std::cout<<"PASS snapshot before activation\n";return EXIT_SUCCESS;}
catch(const std::exception& e){std::cerr<<"FAIL world transition: "<<e.what()<<'\n';return EXIT_FAILURE;}}
