#pragma once
#include "GPlatform/Scene/MultiWorldManager.hpp"
#include "GPlatform/Scene/SceneManager.hpp"
#include "GPlatform/Scene/WorldPersistenceSystem.hpp"
#include <filesystem>
#include <string>
#include <utility>
namespace GPlatform::Scene {
enum class WorldTransitionPhase : unsigned char { Preparing, SnapshotSaved, TargetActivated, Completed, Failed };
struct WorldTransitionEvent { std::string fromWorld; std::string toWorld; WorldTransitionPhase phase=WorldTransitionPhase::Preparing; std::string reason; };
struct WorldTransitionOptions { bool pauseOutgoing=true; std::filesystem::path outgoingSnapshot; };
struct WorldTransitionResult {
 bool success=false; std::string error; std::string fromWorld; std::string toWorld;
 std::size_t preservedEntities=0; std::filesystem::path snapshot;
 explicit operator bool() const noexcept { return success; }
};
// Coordinates the real lifecycle, multi-world activation, persistence and scene-loading APIs.
// Outgoing worlds remain resident: transitions never destroy ECS state or scheduler registrations.
class WorldTransitionSystem final {
public:
 explicit WorldTransitionSystem(MultiWorldManager& worlds, Core::EventBus* events=nullptr) noexcept : m_worlds(worlds),m_events(events) {}
 [[nodiscard]] WorldTransitionResult TransitionToWorld(const std::string& targetId,const WorldTransitionOptions& options={}) {
  const std::string fromId=m_worlds.ActiveWorldId();
  Publish({fromId,targetId,WorldTransitionPhase::Preparing,{}});
  if(targetId.empty()||!m_worlds.ContainsWorld(targetId)) return Failure(fromId,targetId,"Target world does not exist.");
  World* target=m_worlds.GetWorld(targetId); WorldLifecycleManager* targetLifecycle=m_worlds.GetLifecycle(targetId);
  if(!target||!targetLifecycle) return Failure(fromId,targetId,"Target world has no live lifecycle resources.");
  if(fromId==targetId) return {true,{},fromId,targetId,target->EntityCount(),{}};
  World* outgoing=fromId.empty()?nullptr:m_worlds.GetWorld(fromId);
  WorldLifecycleManager* outgoingLifecycle=fromId.empty()?nullptr:m_worlds.GetLifecycle(fromId);
  if(!fromId.empty()&&(!outgoing||!outgoingLifecycle)) return Failure(fromId,targetId,"The active world is not available.");
  const auto initial=targetLifecycle->State();
  if(initial!=WorldLifecycleState::Created&&initial!=WorldLifecycleState::Ready&&initial!=WorldLifecycleState::Paused&&initial!=WorldLifecycleState::Running)
   return Failure(fromId,targetId,"Target world is not in a transition-ready lifecycle state.");
  std::filesystem::path snapshot;
  if(!options.outgoingSnapshot.empty()) {
   if(!outgoing) return Failure(fromId,targetId,"Cannot snapshot because there is no outgoing world.");
   const auto saved=m_persistence.Save(*outgoing,fromId,std::wstring(fromId.begin(),fromId.end()),options.outgoingSnapshot);
   if(!saved) return Failure(fromId,targetId,"Outgoing world snapshot failed: "+saved.error);
   snapshot=saved.path; Publish({fromId,targetId,WorldTransitionPhase::SnapshotSaved,{}});
  }
  std::string error; bool started=false,resumed=false;
  if(initial==WorldLifecycleState::Created) {
   if(!targetLifecycle->Initialize(&error)) return Failure(fromId,targetId,"Target initialization failed: "+error);
   if(!targetLifecycle->Start()) return Failure(fromId,targetId,"Target start failed: "+targetLifecycle->LastError());
   started=true;
  } else if(initial==WorldLifecycleState::Ready) {
   if(!targetLifecycle->Start()) return Failure(fromId,targetId,"Target start failed: "+targetLifecycle->LastError());
   started=true;
  } else if(initial==WorldLifecycleState::Paused) {
   if(!targetLifecycle->Resume()) return Failure(fromId,targetId,"Target resume failed: "+targetLifecycle->LastError());
   resumed=true;
  }
  bool outgoingPaused=false;
  if(options.pauseOutgoing&&outgoingLifecycle&&outgoingLifecycle->State()==WorldLifecycleState::Running) {
   if(!outgoingLifecycle->Pause()) { RollbackTarget(*targetLifecycle,started,resumed); return Failure(fromId,targetId,"Outgoing world could not be paused: "+outgoingLifecycle->LastError()); }
   outgoingPaused=true;
  }
  if(!m_worlds.SetActiveWorld(targetId,&error)) {
   if(outgoingPaused) (void)outgoingLifecycle->Resume();
   RollbackTarget(*targetLifecycle,started,resumed);
   return Failure(fromId,targetId,"World activation failed: "+error);
  }
  Publish({fromId,targetId,WorldTransitionPhase::TargetActivated,{}});
  Publish({fromId,targetId,WorldTransitionPhase::Completed,{}});
  return {true,{},fromId,targetId,outgoing?outgoing->EntityCount():0,snapshot};
 }
 // SceneManager loads a candidate and swaps only after deserialization succeeds.
 // Optional snapshot is committed before opening the destination scene.
 [[nodiscard]] bool TransitionToScene(SceneManager& scenes,const std::filesystem::path& targetPath,std::string* error=nullptr,const std::filesystem::path& outgoingSnapshot={}) {
  if(targetPath.empty()) return Fail(error,"Target scene path cannot be empty.");
  const Scene* current=scenes.GetCurrentScene();
  if(current&&current->dirty) {
   if(!outgoingSnapshot.empty()) {
    if(!SceneSerializer::Save(*current,outgoingSnapshot)) return Fail(error,"Could not save the outgoing scene snapshot.");
   } else if(scenes.GetCurrentPath().empty()) {
    return Fail(error,"The current scene has unsaved changes and no destination path; provide an outgoing snapshot path.");
   } else if(!scenes.SaveCurrentScene()) {
    return Fail(error,"Could not save the outgoing scene; transition was cancelled.");
   }
  } else if(!outgoingSnapshot.empty()) {
   if(!current) return Fail(error,"There is no current scene to snapshot.");
   if(!SceneSerializer::Save(*current,outgoingSnapshot)) return Fail(error,"Could not save the outgoing scene snapshot.");
  }
  if(!scenes.OpenScene(targetPath)) return Fail(error,"Target scene could not be loaded; the current scene was preserved.");
  if(error) error->clear(); return true;
 }
private:
 MultiWorldManager& m_worlds; Core::EventBus* m_events=nullptr; WorldPersistenceSystem m_persistence;
 static void RollbackTarget(WorldLifecycleManager& target,bool started,bool resumed) noexcept {
  if((started||resumed)&&target.State()==WorldLifecycleState::Running) (void)target.Pause();
 }
 void Publish(const WorldTransitionEvent& event) noexcept { if(m_events) try { m_events->Publish(event); } catch(...) {} }
 WorldTransitionResult Failure(const std::string& from,const std::string& to,std::string reason) {
  Publish({from,to,WorldTransitionPhase::Failed,reason}); return {false,std::move(reason),from,to,0,{}};
 }
 static bool Fail(std::string* output,std::string reason) { if(output) *output=std::move(reason); return false; }
};
}
