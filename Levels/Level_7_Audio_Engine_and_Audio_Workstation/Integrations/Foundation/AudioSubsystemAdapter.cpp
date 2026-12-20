#include "AudioSubsystemAdapter.hpp"
#include "DomainGraphAdapter.hpp"
#include <string>
namespace GPlatform::Subsystems::Integrations {
GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr>
AudioSubsystemAdapter::Publish(GPlatform::DependencyGraph::SnapshotStore& store,const Audio::AudioEngine& engine) {
 using namespace GPlatform::DependencyGraph;
 Node n;n.id="audio/engine/"+std::to_string(engine.GetId());n.kind="audio-engine";n.label="GPlatform Audio Engine";n.version="1.0.0";
 n.source={"AudioEngine",std::to_string(engine.GetId()),""};
 n.properties["initialized"]=engine.IsInitialized()?"true":"false";
 n.properties["sample_rate"]=std::to_string(engine.GetSampleRate());n.properties["channels"]=std::to_string(engine.GetChannels());
 const auto memory=engine.GetMemoryBudgetStats();
 n.properties["memory_budget_bytes"]=std::to_string(memory.budgetBytes);
 n.properties["committed_bytes"]=std::to_string(memory.committedBytes);
 n.properties["within_memory_budget"]=memory.withinBudget?"true":"false";
 return DomainGraphAdapter::Publish(store,std::move(n));
}
}