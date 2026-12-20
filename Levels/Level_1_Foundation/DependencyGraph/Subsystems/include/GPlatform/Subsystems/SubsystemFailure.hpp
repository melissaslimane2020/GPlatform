#pragma once
#include "SubsystemErrors.hpp"
#include "SubsystemId.hpp"
#include <cstdint>
namespace GPlatform::Subsystems { struct SubsystemFailure { SubsystemId id;SubsystemError error;std::uint64_t sequence{}; }; }