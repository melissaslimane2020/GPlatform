#include "GPlatform/Scene/WorldTransitionSystem.hpp"
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <vector>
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
TestSnapshotBeforeSwitch();std::cout<<"PASS snapshot before activation\n";return EXIT_SUCCESS;}
catch(const std::exception& e){std::cerr<<"FAIL world transition: "<<e.what()<<'\n';return EXIT_FAILURE;}}
