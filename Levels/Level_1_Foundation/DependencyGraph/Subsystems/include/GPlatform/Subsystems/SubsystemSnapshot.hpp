#pragma once
#include "LifecycleState.hpp"
#include "Registry.hpp"
#include <map>
#include <vector>
namespace GPlatform::Subsystems { struct SubsystemSnapshot { SubsystemId id;SubsystemVersion version;LifecycleState state{LifecycleState::Registered}; };class SubsystemSnapshotStore { public:static std::vector<SubsystemSnapshot> Capture(const SubsystemRegistry&,const std::map<SubsystemId,LifecycleState>&);}; }