#pragma once
#include "LifecycleCallbacks.hpp"
#include "SubsystemDependency.hpp"
#include "SubsystemPlatformConstraints.hpp"
#include "SubsystemVersion.hpp"
#include <string>
#include <vector>
namespace GPlatform::Subsystems { struct SubsystemDescriptor { SubsystemId id;SubsystemVersion version;std::string description;SubsystemPlatformConstraints platform;std::vector<SubsystemDependency> dependencies;LifecycleCallbacks lifecycle; }; }