#pragma once
#include "SubsystemDescriptor.hpp"
#include "SubsystemErrors.hpp"
#include <set>
#include <string_view>
#include <vector>
namespace GPlatform::Subsystems { class DependencyValidator { public:static Result<void> Validate(const std::vector<SubsystemDescriptor>&,std::string_view,const std::set<std::string>&); }; }