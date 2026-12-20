#pragma once
#include "LifecycleState.hpp"
#include "Registry.hpp"
#include <map>
#include <vector>
namespace GPlatform::Subsystems { class ShutdownCoordinator { public:static std::vector<SubsystemError> Shutdown(const SubsystemRegistry&,const std::vector<SubsystemId>&,std::map<SubsystemId,LifecycleState>&); }; }