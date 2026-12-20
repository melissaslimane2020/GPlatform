#pragma once
#include <map>
#include <optional>
#include <string>
#include <string_view>
namespace GPlatform::Subsystems { class SubsystemConfiguration { std::map<std::string,std::string> values_;public:void Set(std::string,std::string);std::optional<std::string> Get(std::string_view)const;const auto& Values()const{return values_;} }; }