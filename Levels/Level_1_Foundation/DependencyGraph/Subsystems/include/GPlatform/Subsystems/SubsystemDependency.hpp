#pragma once
#include "SubsystemId.hpp"
#include "SubsystemVersion.hpp"
#include <optional>
namespace GPlatform::Subsystems { enum class DependencyKind { Required, Optional };struct SubsystemDependency { SubsystemId id;DependencyKind kind{DependencyKind::Required};std::optional<SubsystemVersion> minimum,maximum; }; }