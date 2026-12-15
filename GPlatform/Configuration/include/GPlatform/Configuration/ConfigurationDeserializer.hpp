#pragma once
#include "ConfigurationResult.hpp"
#include "ConfigurationValue.hpp"
#include <string_view>
namespace GPlatform::Configuration { class ConfigurationDeserializer { public: ConfigurationResult<ConfigurationValue::Object> Deserialize(std::string_view)const; }; }

