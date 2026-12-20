#include "GPlatform/Configuration/Configuration.hpp"

namespace {
void ConsumeCredential(const GPlatform::Configuration::ConfigurationValue& credential) {
    // Pass the borrowed value directly to the authenticated transport here.
    // Do not stringify it, capture it, or retain a copy after this call.
    (void)credential;
}
}

int main() {
    using namespace GPlatform::Configuration;
    ConfigurationService configuration;
    const auto path = ConfigurationPath::Parse("service.access_token");
    if (!path) return 1;

    ConfigurationRule rule;
    rule.path = path.Value();
    rule.expected_type = "string";
    rule.sensitivity = ConfigurationSensitivity::Sensitive;
    if (!configuration.Define(std::move(rule))) return 2;

    configuration.SetSecretAuthorizer([](const std::string& principal,
        const ConfigurationPath&, ConfigurationSecretOperation operation) {
        return principal == "service-runtime" && operation == ConfigurationSecretOperation::Read;
    });

    auto credential = configuration.GetSecret(path.Value(), "service-runtime");
    if (!credential) return 3;
    ConsumeCredential(credential.Value().Reveal());
    // The non-copyable RAII wrapper wipes its owned value at scope exit.
    // This cannot erase copies created by ConsumeCredential or external libraries.
    return 0;
}
