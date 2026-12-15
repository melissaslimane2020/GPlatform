#pragma once
#include "ConfigurationResult.hpp"
#include <string>
#include <string_view>
#include <utility>
#include <vector>
namespace GPlatform::Configuration {
class ConfigurationPath {
 std::vector<std::string> segments_;
public:
 ConfigurationPath()=default; explicit ConfigurationPath(std::vector<std::string> s):segments_(std::move(s)){}
 static ConfigurationResult<ConfigurationPath> Parse(std::string_view);
 const std::vector<std::string>& Segments()const noexcept{return segments_;}
 std::string ToString()const; bool Empty()const noexcept{return segments_.empty();}
 ConfigurationPath Child(std::string segment)const;
 friend bool operator==(const ConfigurationPath&,const ConfigurationPath&)=default;
};
}
