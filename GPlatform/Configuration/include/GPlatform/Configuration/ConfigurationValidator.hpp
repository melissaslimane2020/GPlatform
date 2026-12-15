#pragma once
#include "ConfigurationSchema.hpp"
#include "ConfigurationResult.hpp"
namespace GPlatform::Configuration {
class ConfigurationValidator { public: ConfigurationResult<void> Validate(const ConfigurationValue::Object&,const ConfigurationSchema&)const; };
}

