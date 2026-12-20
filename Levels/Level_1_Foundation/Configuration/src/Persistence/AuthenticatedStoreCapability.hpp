#pragma once

#include "GPlatform/Configuration/ConfigurationStore.hpp"

namespace GPlatform::Configuration {

// Opaque proof object. Only the file-store factory can create one; third-party
// providers may implement the marker interface but cannot manufacture a token.
class AuthenticatedStoreToken final {
    AuthenticatedStoreToken() = default;
    friend std::shared_ptr<ConfigurationStore> CreateFileConfigurationStore(
        std::string, ConfigurationSaveFaultInjector,
        std::shared_ptr<ConfigurationSecretProtector>,
        std::shared_ptr<ConfigurationAuthenticator>);
};

class AuthenticatedConfigurationStoreCapability {
public:
    virtual ~AuthenticatedConfigurationStoreCapability() = default;
    [[nodiscard]] virtual const AuthenticatedStoreToken* AuthenticatedToken() const noexcept = 0;
};

[[nodiscard]] bool IsTrustedAuthenticatedConfigurationStore(
    const ConfigurationStore* store) noexcept;

} // namespace GPlatform::Configuration
