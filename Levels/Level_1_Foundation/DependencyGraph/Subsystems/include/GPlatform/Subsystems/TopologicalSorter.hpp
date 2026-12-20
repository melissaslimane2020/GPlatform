#pragma once
#include "SubsystemDependencyGraph.hpp"
#include <vector>
namespace GPlatform::Subsystems { class TopologicalSorter { public:static Result<std::vector<SubsystemId>> Sort(const SubsystemDependencyGraph&); }; }