#pragma once
#include "Registry.hpp"
#include <set>
#include <string_view>
#include <vector>
namespace GPlatform::Subsystems { class SubsystemQuery { public:static std::vector<SubsystemDescriptor> ByPlatform(const SubsystemRegistry&,std::string_view,const std::set<std::string>& capabilities={}); }; }