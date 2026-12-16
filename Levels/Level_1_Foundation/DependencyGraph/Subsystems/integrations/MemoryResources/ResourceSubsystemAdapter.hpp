#pragma once
#include "GPlatform/Subsystems/Subsystems.hpp"
namespace GPlatform::Subsystems::Integrations { class ResourceSubsystemAdapter { public: static Result<void> Register(SubsystemRegistry&r,SubsystemDescriptor d){return r.Register(std::move(d));} }; }
