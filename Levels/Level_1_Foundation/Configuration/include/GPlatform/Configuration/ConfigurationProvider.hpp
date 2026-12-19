#pragma once
#include "ConfigurationContext.hpp"
#include "ConfigurationValue.hpp"
#include <optional>
#include <string>

namespace GPlatform::Configuration {
class ConfigurationProvider {
public:
    virtual ~ConfigurationProvider() = default;
    virtual std::optional<ConfigurationValue> Get(const std::string& key) const = 0;
    // Context-aware providers may specialize values for any active context dimension
    // (application, environment, platform, tenant, project, workspace, user, device,
    // session, task, policy scope or feature). Existing providers remain context-independent.
    virtual std::optional<ConfigurationValue> Get(
        const std::string& key, const ConfigurationContext& context) const {
        (void)context;
        return Get(key);
    }
    // Stable, non-empty and unique identity required for registration and provenance.
    virtual std::string SourceName() const = 0;
};
}
