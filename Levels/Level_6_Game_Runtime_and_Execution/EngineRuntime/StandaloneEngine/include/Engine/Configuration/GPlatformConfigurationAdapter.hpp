#pragma once
#if defined(ENGINE_HAS_GPLATFORM_CONFIGURATION)
#include "Engine/Configuration/ConfigStore.hpp"
#include "Engine/Core/Error.hpp"
#include "GPlatform/Configuration/ConfigurationService.hpp"
#include <string>
#include <vector>

namespace Engine {

enum class ConfigurationBindingKind { String, Integer, Boolean, Real };

struct ConfigurationBinding {
    std::string engine_key;
    GPlatform::Configuration::ConfigurationPath service_path;
    ConfigurationBindingKind kind{ConfigurationBindingKind::String};
};

// Runtime adapter: the Foundation ConfigurationService is authoritative;
// ConfigStore remains a compatibility view for existing Engine consumers.
class GPlatformConfigurationAdapter final {
public:
    GPlatformConfigurationAdapter(GPlatform::Configuration::ConfigurationService& service,
        GPlatform::Configuration::ConfigurationPrincipal principal)
        : service_(service),principal_(std::move(principal)) {}

    Result<void> Pull(ConfigStore& destination,const std::vector<ConfigurationBinding>& bindings) const;
    Result<void> Push(const ConfigStore& source,const std::vector<ConfigurationBinding>& bindings) const;

private:
    static Result<void> ValidateBindings(const std::vector<ConfigurationBinding>& bindings);
    static Result<std::string> ToEngineString(const GPlatform::Configuration::ConfigurationValue& value,
        ConfigurationBindingKind kind,const std::string& key);
    static Result<GPlatform::Configuration::ConfigurationValue> FromEngineString(
        const std::string& value,ConfigurationBindingKind kind,const std::string& key);
    static Error ConvertError(const GPlatform::Configuration::ConfigurationError& error);
    GPlatform::Configuration::ConfigurationService& service_;
    GPlatform::Configuration::ConfigurationPrincipal principal_;
};

} // namespace Engine

#endif // ENGINE_HAS_GPLATFORM_CONFIGURATION
