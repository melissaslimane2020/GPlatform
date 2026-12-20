#pragma once
#include "SubsystemId.hpp"
#include <cstdint>
#include <map>
#include <string>
#include <vector>
namespace GPlatform::Subsystems { struct DependencyStage { std::vector<SubsystemId> subsystems; };struct DependencyPlan { std::vector<SubsystemId> startup_order,shutdown_order;std::vector<DependencyStage> stages;std::map<SubsystemId,std::vector<SubsystemId>> ordering_reasons,dependents;std::vector<std::string> diagnostics;std::uint64_t registry_revision{}; }; }