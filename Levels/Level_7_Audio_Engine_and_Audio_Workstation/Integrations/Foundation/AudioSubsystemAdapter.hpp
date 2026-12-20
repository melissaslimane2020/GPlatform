#pragma once\n#include "GPlatform/Subsystems/Subsystems.hpp"
#include "GPlatform/DependencyGraph/Graph.hpp"
#include "GPlatform/Audio/AudioEngine.hpp"
namespace GPlatform::Subsystems::Integrations {
class AudioSubsystemAdapter final {
public:
 static GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr> Publish(
  GPlatform::DependencyGraph::SnapshotStore&,const Audio::AudioEngine&);
 static Result<void> Register(SubsystemRegistry& r,SubsystemDescriptor d){return r.Register(std::move(d));}
};
}