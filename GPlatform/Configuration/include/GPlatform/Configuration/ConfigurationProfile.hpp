#pragma once
#include "ConfigurationValue.hpp"
#include <string>
namespace GPlatform::Configuration { struct ConfigurationProfile { std::string name; ConfigurationValue::Object values; }; }

