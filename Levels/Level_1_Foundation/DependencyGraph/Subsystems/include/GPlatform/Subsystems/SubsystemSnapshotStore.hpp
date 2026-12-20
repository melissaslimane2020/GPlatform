#pragma once
#include "Registry.hpp"
#include "SubsystemSnapshot.hpp"
#include <map>
#include <vector>
namespace GPlatform::Subsystems { class SubsystemSnapshotStore { public:static std::vector<SubsystemSnapshot> Capture(const SubsystemRegistry&,const std::map<SubsystemId,LifecycleState>&); }; }
