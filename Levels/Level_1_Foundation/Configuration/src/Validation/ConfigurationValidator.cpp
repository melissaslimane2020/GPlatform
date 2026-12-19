#include "GPlatform/Configuration/ConfigurationValidator.hpp"
#include <cmath>
#include <type_traits>

namespace GPlatform::Configuration {

ConfigurationResult<void> ConfigurationValidator::ValidateValue(
    const ConfigurationPath& path, const ConfigurationValue& value,
    const ConfigurationSchema& schema) const {
    const auto* rule = schema.Find(path);
    if (!rule) return {};

    if (rule->expected_type && value.TypeName() != *rule->expected_type) {
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::TypeMismatch,
            "Expected " + *rule->expected_type + ", received " + value.TypeName(),
            path.ToString());
    }

    double number = 0.0;
    bool numeric = false;
    if (const auto* integer = std::get_if<std::int64_t>(&value.Data())) {
        number = static_cast<double>(*integer);
        numeric = true;
    } else if (const auto* real = std::get_if<double>(&value.Data())) {
        number = *real;
        numeric = true;
    }

    if (numeric && !std::isfinite(number)) {
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::ValidationFailed,
            "Non-finite numeric configuration values are not allowed", path.ToString());
    }
    if ((rule->minimum || rule->maximum) && !numeric) {
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::TypeMismatch,
            "Numeric bounds require a numeric value", path.ToString());
    }
    if (rule->minimum && number < *rule->minimum) {
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::ValidationFailed, "Value is below minimum", path.ToString());
    }
    if (rule->maximum && number > *rule->maximum) {
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::ValidationFailed, "Value exceeds maximum", path.ToString());
    }
    return {};
}

ConfigurationResult<void> ConfigurationValidator::Validate(
    const ConfigurationValue::Object& values, const ConfigurationSchema& schema) const {
    for (const auto& rule : schema.Rules()) {
        const auto key = rule.path.ToString();
        const auto found = values.find(key);
        if (found == values.end()) {
            if (rule.required) {
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::ValidationFailed, "Required value is missing", key);
            }
            continue;
        }
        auto valid = ValidateValue(rule.path, found->second, schema);
        if (!valid) return valid;
    }
    return {};
}

} // namespace GPlatform::Configuration
