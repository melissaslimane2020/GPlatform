#pragma once
#include "LifecycleState.hpp"
#include "SubsystemErrors.hpp"
#include "SubsystemId.hpp"
#include <map>
namespace GPlatform::Subsystems { class SubsystemRecovery { public:static Result<void> Quarantine(const SubsystemId&,std::map<SubsystemId,LifecycleState>&);static Result<void> Reset(const SubsystemId&,std::map<SubsystemId,LifecycleState>&); }; }