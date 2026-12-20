#pragma once
#include "Registry.hpp"
#include "StartupTransaction.hpp"
#include <vector>
namespace GPlatform::Subsystems { class RollbackManager { public:static std::vector<SubsystemError> Rollback(const SubsystemRegistry&,const StartupTransaction&); }; }