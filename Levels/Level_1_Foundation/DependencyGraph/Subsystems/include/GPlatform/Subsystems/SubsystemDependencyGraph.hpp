#pragma once
#include "DependencyPlan.hpp"
#include "SubsystemErrors.hpp"
#include <map>
#include <set>
namespace GPlatform::Subsystems { class SubsystemDependencyGraph { std::map<SubsystemId,std::set<SubsystemId>> edges_;public:Result<void> AddNode(const SubsystemId&);Result<void> AddDependency(const SubsystemId&,const SubsystemId&);Result<void> RemoveNode(const SubsystemId&);Result<DependencyPlan> BuildPlan()const;const auto& Edges()const{return edges_;} }; }