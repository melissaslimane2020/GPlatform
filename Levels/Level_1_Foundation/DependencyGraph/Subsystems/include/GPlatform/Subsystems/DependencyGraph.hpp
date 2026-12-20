#pragma once
#include "Registry.hpp"
namespace GPlatform::Subsystems {
class SubsystemDependencyGraph{std::map<SubsystemId,std::set<SubsystemId>>edges_;public:Result<void>AddNode(const SubsystemId&);Result<void>AddDependency(const SubsystemId&,const SubsystemId&);Result<void>RemoveNode(const SubsystemId&);Result<DependencyPlan>BuildPlan()const;const auto&Edges()const{return edges_;}};
class DependencyGraphBuilder{public:static Result<SubsystemDependencyGraph>Build(const std::vector<SubsystemDescriptor>&);};
class DependencyValidator{public:static Result<void>Validate(const std::vector<SubsystemDescriptor>&,std::string_view,const std::set<std::string>&);};
class TopologicalSorter{public:static Result<std::vector<SubsystemId>>Sort(const SubsystemDependencyGraph&);};
class DependencyResolver{public:static Result<DependencyPlan>Resolve(const SubsystemRegistry&,std::string_view platform={},const std::set<std::string>&capabilities={});};
}