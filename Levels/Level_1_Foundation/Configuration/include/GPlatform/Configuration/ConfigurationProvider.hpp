#pragma once
#include "ConfigurationValue.hpp"
#include <optional>
namespace GPlatform::Configuration {
class ConfigurationProvider { public: virtual ~ConfigurationProvider()=default; virtual std::optional<ConfigurationValue> Get(const std::string& key)const=0; };
}

