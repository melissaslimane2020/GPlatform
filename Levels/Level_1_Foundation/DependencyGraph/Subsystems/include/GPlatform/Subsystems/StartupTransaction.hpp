#pragma once
#include "SubsystemId.hpp"
#include <vector>
namespace GPlatform::Subsystems { class StartupTransaction { std::vector<SubsystemId> completed_;public:void Commit(const SubsystemId& id){completed_.push_back(id);}const auto& Completed()const{return completed_;} }; }