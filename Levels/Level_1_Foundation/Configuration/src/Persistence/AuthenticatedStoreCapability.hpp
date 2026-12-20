#pragma once

#include "GPlatform/Configuration/ConfigurationStore.hpp"

namespace GPlatform::Configuration {

// Private implementation contract. This marker is not part of the installed
// public headers and can only be issued by the file-store implementation.
class AuthenticatedConfigurationStoreCapability {
public:
    virtual ~AuthenticatedConfigurationStoreCapability() = default;
    [[nodiscard]] virtual bool HasInitializedAuthenticator() const noexcept = 0;
};

[[nodiscard]] bool IsTrustedAuthenticatedConfigurationStore(
    const ConfigurationStore* store) noexcept;

} // namespace GPlatform::Configuration
