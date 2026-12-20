#pragma once
#include "LifecycleState.hpp"
#include "SubsystemId.hpp"
#include "SubsystemVersion.hpp"
namespace GPlatform::Subsystems { struct SubsystemSnapshot { SubsystemId id;SubsystemVersion version;LifecycleState state{LifecycleState::Registered}; }; }
