#pragma once
#include "Registry.hpp"
#include <optional>
#include <utility>
namespace GPlatform::Subsystems { class SubsystemHandle { SubsystemId id_;const SubsystemRegistry* registry_{};public:SubsystemHandle()=default;SubsystemHandle(SubsystemId id,const SubsystemRegistry& registry):id_(std::move(id)),registry_(&registry){}bool Valid()const;std::optional<SubsystemDescriptor> Get()const;const SubsystemId& Id()const{return id_;} }; }