#pragma once
#include "ConfigurationValue.hpp"
#include <cstdint>
#include <string>
namespace GPlatform::Configuration { struct ConfigurationChangedEvent { std::string key; ConfigurationValue old_value; ConfigurationValue new_value; std::uint64_t revision{}; }; }

