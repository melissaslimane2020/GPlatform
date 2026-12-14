#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace GPlatform::Core
{
    // Windows-backed protection for configuration files and individual secret values.
    // DPAPI binds protected values to the current Windows user by default.
    class ConfigurationSecurity final
    {
    public:
        [[nodiscard]] static bool ApplyPrivateFilePermissions(
            const std::filesystem::path& path, std::string* error = nullptr);
        [[nodiscard]] static bool ProtectSecret(
            std::string_view plaintext, std::string& protectedValue, std::string* error = nullptr);
        [[nodiscard]] static bool UnprotectSecret(
            std::string_view protectedValue, std::string& plaintext, std::string* error = nullptr);
        [[nodiscard]] static bool IsSensitiveKey(std::string_view key) noexcept;
        [[nodiscard]] static std::string Redact(std::string_view key, std::string_view value);
    };
}
