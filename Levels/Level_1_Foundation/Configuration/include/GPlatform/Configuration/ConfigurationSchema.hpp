#pragma once
#include "ConfigurationPath.hpp"
#include "ConfigurationValue.hpp"
#include <optional>
#include <vector>

namespace GPlatform::Configuration {

enum class ConfigurationSensitivity {
    Public,
    Sensitive
};

struct ConfigurationRule {
    ConfigurationPath path;
    std::optional<std::string> expected_type;
    std::optional<ConfigurationValue> default_value;
    bool required{false};
    std::optional<double> minimum;
    std::optional<double> maximum;
    ConfigurationSensitivity sensitivity{ConfigurationSensitivity::Public};
};

class ConfigurationSchema {
    std::vector<ConfigurationRule> rules_;
public:
    ConfigurationResult<void> AddRule(ConfigurationRule rule);
    const std::vector<ConfigurationRule>& Rules() const noexcept { return rules_; }
    const ConfigurationRule* Find(const ConfigurationPath&) const noexcept;
};

}
