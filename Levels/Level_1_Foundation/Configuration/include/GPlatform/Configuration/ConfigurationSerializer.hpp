#pragma once
#include "ConfigurationResult.hpp"
#include "ConfigurationValue.hpp"
#include <string>
namespace GPlatform::Configuration { class ConfigurationSerializer { public: ConfigurationResult<std::string> Serialize(const ConfigurationValue::Object&)const; }; }

