#pragma once
#include "ConfigurationContext.hpp"
#include "ConfigurationSchema.hpp"
#include "ConfigurationValidator.hpp"
#include <map>
#include <string>
#include <vector>

namespace GPlatform::Configuration {

struct ConfigurationDefaultDescriptor {
    std::string path;
    ConfigurationValue value;
    std::string owner;
    std::uint32_t contract_version{};
    std::string rationale;
};

class ConfigurationDefaultsRegistry {
    std::vector<ConfigurationDefaultDescriptor> entries_;
public:
    static ConfigurationResult<ConfigurationDefaultsRegistry> FromSchema(
        const ConfigurationSchema& schema,
        const ConfigurationValidator& validator,
        const ConfigurationContext& context = {}) {
        ConfigurationDefaultsRegistry registry;
        for (const auto& rule : schema.Rules()) {
            if (!rule.default_value) continue;
            if (rule.owner.empty())
                return ConfigurationResult<ConfigurationDefaultsRegistry>::Failure(
                    ConfigurationErrorCode::ValidationFailed,
                    "A default value requires an explicit schema owner", rule.path.ToString());
            const auto& rationale = !rule.documentation.empty() ? rule.documentation : rule.description;
            if (rationale.empty())
                return ConfigurationResult<ConfigurationDefaultsRegistry>::Failure(
                    ConfigurationErrorCode::ValidationFailed,
                    "A default value requires documented rationale", rule.path.ToString());
            if (rule.sensitivity == ConfigurationSensitivity::Sensitive ||
                rule.sensitivity == ConfigurationSensitivity::Confidential)
                return ConfigurationResult<ConfigurationDefaultsRegistry>::Failure(
                    ConfigurationErrorCode::Security,
                    "Sensitive configuration values cannot be registered as defaults", rule.path.ToString());
            auto valid = validator.ValidateValue(rule.path, *rule.default_value, schema, context);
            if (!valid) return valid.Error();
            registry.entries_.push_back({
                rule.path.ToString(), *rule.default_value, rule.owner,
                schema.ContractVersion(), rationale
            });
        }
        return registry;
    }

    const std::vector<ConfigurationDefaultDescriptor>& Entries() const noexcept {
        return entries_;
    }

    ConfigurationValue::Object BuildValues() const {
        ConfigurationValue::Object values;
        for (const auto& entry : entries_)
            values.emplace(entry.path, entry.value);
        return values;
    }
};

// Defaults are derived from the active schema, never duplicated in a second
// handwritten key/value table.
inline ConfigurationResult<ConfigurationValue::Object> MakeDefaultConfiguration(
    const ConfigurationSchema& schema,
    const ConfigurationValidator& validator,
    const ConfigurationContext& context = {}) {
    auto registry = ConfigurationDefaultsRegistry::FromSchema(schema, validator, context);
    if (!registry) return registry.Error();
    return registry.Value().BuildValues();
}

}
