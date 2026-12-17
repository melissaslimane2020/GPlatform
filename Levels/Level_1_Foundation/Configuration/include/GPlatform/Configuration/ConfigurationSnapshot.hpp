#pragma once
#include "ConfigurationValue.hpp"
#include <cstdint>
#include <functional>
#include <map>
#include <string>

namespace GPlatform::Configuration {
struct ConfigurationSnapshot {
    std::uint64_t revision{0};
    ConfigurationValue::Object values;
    unsigned format_version{1};
    std::string active_profile;
    std::map<std::string, std::string, std::less<>> value_sources;
};
}
