#pragma once
#include <set>
#include <string>
#include <string_view>
namespace GPlatform::Subsystems { struct SubsystemPlatformConstraints { std::set<std::string> allowed_platforms,required_capabilities;bool Allows(std::string_view,const std::set<std::string>&)const; }; }