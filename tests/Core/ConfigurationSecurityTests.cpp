#include "GPlatform/Core/ConfigurationSecurity.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace
{
    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }
}

int main()
{
    using GPlatform::Core::ConfigurationSecurity;
    try
    {
        std::string protectedValue;
        std::string error;
        const std::string secret = "gplatform-test-secret-7f31";
        Require(ConfigurationSecurity::ProtectSecret(secret, protectedValue, &error),
            "DPAPI failed to protect a secret");
        Require(protectedValue.starts_with("dpapi:v1:"), "protected value has no versioned envelope");
        Require(protectedValue.find(secret) == std::string::npos, "plaintext secret leaked into protected value");

        std::string recovered;
        Require(ConfigurationSecurity::UnprotectSecret(protectedValue, recovered, &error),
            "DPAPI failed to recover a secret for the same user");
        Require(recovered == secret, "DPAPI round-trip changed the secret");
        Require(!ConfigurationSecurity::UnprotectSecret("dpapi:v1:not-hex", recovered, &error),
            "malformed protected data was accepted");
        Require(!ConfigurationSecurity::UnprotectSecret("plaintext", recovered, &error),
            "plaintext was accepted as a protected envelope");

        Require(ConfigurationSecurity::IsSensitiveKey("services.api_key"),
            "API key was not classified as sensitive");
        Require(ConfigurationSecurity::IsSensitiveKey("auth.refresh_token"),
            "refresh token was not classified as sensitive");
        Require(ConfigurationSecurity::Redact("database.password", secret) == "[REDACTED]",
            "password was not redacted");
        Require(ConfigurationSecurity::Redact("renderer.vsync", "true") == "true",
            "non-sensitive configuration value was incorrectly redacted");

        const auto path = std::filesystem::temp_directory_path() / "gplatform-configuration-security-test.cfg";
        {
            std::ofstream file(path, std::ios::binary | std::ios::trunc);
            Require(static_cast<bool>(file), "could not create ACL test file");
            file << "safe = true\n";
        }
        Require(ConfigurationSecurity::ApplyPrivateFilePermissions(path, &error),
            "Windows refused to apply the private configuration ACL");
        std::filesystem::remove(path);

        std::cout << "Configuration security tests passed.\n";
        return 0;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "Configuration security test failed: " << exception.what() << '\n';
        return 1;
    }
}
