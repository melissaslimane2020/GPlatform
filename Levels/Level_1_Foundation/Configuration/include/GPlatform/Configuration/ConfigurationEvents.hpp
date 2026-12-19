#pragma once
#include "ConfigurationValue.hpp"
#include <cstdint>
#include <string>

namespace GPlatform::Configuration {

enum class ConfigurationChangeOperation {
    Set,
    Erase
};

struct ConfigurationChangedEvent {
    std::string key;
    ConfigurationValue old_value;
    ConfigurationValue new_value;
    std::uint64_t revision{};
    ConfigurationChangeOperation operation{ConfigurationChangeOperation::Set};
};

}
