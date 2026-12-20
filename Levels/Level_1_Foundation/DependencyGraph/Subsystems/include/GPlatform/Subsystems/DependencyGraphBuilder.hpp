#pragma once
#include "SubsystemDependencyGraph.hpp"
#include "SubsystemDescriptor.hpp"
#include <vector>
namespace GPlatform::Subsystems { class DependencyGraphBuilder { public:static Result<SubsystemDependencyGraph> Build(const std::vector<SubsystemDescriptor>&); }; }