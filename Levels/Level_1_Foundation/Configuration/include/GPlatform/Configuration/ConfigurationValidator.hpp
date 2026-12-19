#pragma once
#include "ConfigurationSchema.hpp"
#include "ConfigurationContext.hpp"
#include "ConfigurationResult.hpp"
namespace GPlatform::Configuration {
class ConfigurationValidator {
public:
 ConfigurationResult<void> ValidateValue(const ConfigurationPath&,const ConfigurationValue&,const ConfigurationSchema&)const;
 ConfigurationResult<void> ValidateValue(const ConfigurationPath&,const ConfigurationValue&,const ConfigurationSchema&,const ConfigurationContext&)const;
 ConfigurationResult<void> Validate(const ConfigurationValue::Object&,const ConfigurationSchema&)const;
 ConfigurationResult<void> Validate(const ConfigurationValue::Object&,const ConfigurationSchema&,const ConfigurationContext&)const;
};
}