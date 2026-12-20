#pragma once
#include "DependencyGraphBuilder.hpp"
#include "DependencyValidator.hpp"
#include "Registry.hpp"
#include <set>
#include <string_view>
namespace GPlatform::Subsystems { class DependencyResolver { public:static Result<DependencyPlan> Resolve(const SubsystemRegistry&,std::string_view platform={},const std::set<std::string>& capabilities={}); }; }