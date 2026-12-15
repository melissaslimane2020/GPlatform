#pragma once
#include "ConfigurationValue.hpp"
#include <cstdint>
#include <map>
namespace GPlatform::Configuration {
struct ConfigurationSnapshot { std::uint64_t revision{0}; ConfigurationValue::Object values; };
}

