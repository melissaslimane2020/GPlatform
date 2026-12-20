#include "GPlatform/Configuration/Configuration.hpp"
#include <string>

namespace {
void ConsumeCredential(const GPlatform::Configuration::ConfigurationValue& credential) {
    // Pass the borrowed value directly to the authenticated transport here.
    // Do not stringify it, capture it, or retain a copy after this call.
    (void)credential;
}
}

int ConsumeConfiguredCredential(
    GPlatform::Configuration::ConfigurationService& configuration,
    const GPlatform::Configuration::ConfigurationPath& path,
    const std::string& trustedPrincipal) {
    // The host has already established the principal and populated the secret
    // through its trusted bootstrap/credential-provider path.
    auto secret = configuration.GetSecret(path, trustedPrincipal);
    if (!secret) return 1;
    ConsumeCredential(secret.Value().Reveal());
    // The non-copyable RAII wrapper wipes its owned value at scope exit.
    // This cannot erase copies created by ConsumeCredential or external libraries.
    return 0;
}
