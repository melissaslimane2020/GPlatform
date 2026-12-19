#pragma once
#include "ConfigurationValue.hpp"
#include <optional>
#include <string>

namespace GPlatform::Configuration {
class ConfigurationProvider {
public:
    virtual ~ConfigurationProvider() = default;
    virtual std::optional<ConfigurationValue> Get(const std::string& key) const = 0;
    // Stable, non-empty and unique identity required for registration and provenance.
    virtual std::string SourceName() const = 0;
};
}
