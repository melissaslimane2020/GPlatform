#pragma once

#include "GPlatform/Configuration/ConfigurationStore.hpp"
#include <memory>

namespace GPlatform::Configuration {

// Opaque proof object bound to the exact live file-store instance. Only the
// file-store factory can create it; a provider cannot transfer it to a wrapper.
class AuthenticatedStoreToken final {
    explicit AuthenticatedStoreToken(std::weak_ptr<const ConfigurationStore> owner)
        : owner_(std::move(owner)) {}
    std::weak_ptr<const ConfigurationStore> owner_;
    friend std::shared_ptr<ConfigurationStore> CreateFileConfigurationStore(
        std::string, ConfigurationSaveFaultInjector,
        std::shared_ptr<ConfigurationSecretProtector>,
        std::shared_ptr<ConfigurationAuthenticator>);
    friend bool IsTrustedAuthenticatedConfigurationStore(
        const ConfigurationStore*) noexcept;
};

class AuthenticatedConfigurationStoreCapability {
public:
    virtual ~AuthenticatedConfigurationStoreCapability() = default;
    [[nodiscard]] virtual std::shared_ptr<const AuthenticatedStoreToken>
        AuthenticatedToken() const noexcept = 0;
};

[[nodiscard]] bool IsTrustedAuthenticatedConfigurationStore(
    const ConfigurationStore* store) noexcept;

} // namespace GPlatform::Configuration
