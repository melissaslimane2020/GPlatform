#pragma once
// Compatibility umbrella for independent lifecycle utility contracts.
#include "SubsystemConfiguration.hpp"
#include "SubsystemQuery.hpp"
#include "SubsystemFactory.hpp"
#include "SubsystemHandle.hpp"
#include <vector>
namespace GPlatform::Subsystems { using SubsystemErrors=std::vector<SubsystemError>; }
