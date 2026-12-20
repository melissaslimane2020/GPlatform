#include "AudioSubsystemAdapter.hpp"
#include "DomainGraphAdapter.hpp"
#include <set>
#include <string>
#include <vector>
namespace GPlatform::Subsystems::Integrations {
GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr>
AudioSubsystemAdapter::Publish(GPlatform::DependencyGraph::SnapshotStore& store,const Audio::AudioEngine& engine) {
 using namespace GPlatform::DependencyGraph;
 std::vector<Node> nodes;std::vector<Edge> edges;const auto engineId="audio/engine/"+std::to_string(engine.GetId());
 Node n;n.id=engineId;n.kind="audio-engine";n.label="GPlatform Audio Engine";
 n.source={"AudioEngine",std::to_string(engine.GetId()),""};
 n.properties["initialized"]=engine.IsInitialized()?"true":"false";
 n.properties["sample_rate"]=std::to_string(engine.GetSampleRate());n.properties["channels"]=std::to_string(engine.GetChannels());
 const auto memory=engine.GetMemoryBudgetStats();
 n.properties["memory_budget_bytes"]=std::to_string(memory.budgetBytes);
 n.properties["committed_bytes"]=std::to_string(memory.committedBytes);
 n.properties["within_memory_budget"]=memory.withinBudget?"true":"false";
 nodes.push_back(std::move(n));
 const auto busNames=engine.GetBusNames();std::set<std::string> known(busNames.begin(),busNames.end());
 std::set<std::string> emitted;
 for(const auto& name:busNames){
  if(name.empty())continue;
  Node bus;bus.id="audio/bus/"+name;bus.kind="audio-bus";bus.label=name;bus.source={"AudioEngine",std::to_string(engine.GetId()),""};
  const auto parent=engine.GetBusParent(name);bus.properties["parent"]=parent;
  if(emitted.insert(bus.id).second)nodes.push_back(std::move(bus));
  Edge owned;owned.id=engineId+".contains."+name;owned.from=engineId;owned.to="audio/bus/"+name;owned.type=EdgeType::Contains;owned.source={"AudioEngine",std::to_string(engine.GetId()),""};owned.reason="Audio engine owns this live mix bus.";edges.push_back(std::move(owned));
  if(!parent.empty()&&parent!=name){
   const auto parentId="audio/bus/"+parent;
   if(!known.contains(parent)&&emitted.insert(parentId).second){Node parentNode;parentNode.id=parentId;parentNode.kind="audio-bus-reference";parentNode.label=parent;parentNode.source={"AudioEngine",std::to_string(engine.GetId()),""};nodes.push_back(std::move(parentNode));}
   Edge hierarchy;hierarchy.id=parentId+".contains."+name;hierarchy.from=parentId;hierarchy.to="audio/bus/"+name;hierarchy.type=EdgeType::Contains;hierarchy.source={"AudioEngine",std::to_string(engine.GetId()),""};hierarchy.reason="Audio bus inherits its parent routing hierarchy.";edges.push_back(std::move(hierarchy));
  }
 }
 return DomainGraphAdapter::PublishBatch(store,std::move(nodes),std::move(edges),std::nullopt,{"AudioEngine"},{"AudioEngine"});
}
}