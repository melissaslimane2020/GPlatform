#pragma once
#include "ConfigurationIntegrity.hpp"
#include "ConfigurationSecretProtector.hpp"
#include <memory>
#include <mutex>
#include <string>

namespace GPlatform::Configuration {

class ConfigurationAuthenticator final {
public:
    ConfigurationAuthenticator(std::string protected_key_path,
        std::shared_ptr<ConfigurationSecretProtector> protector);
    ~ConfigurationAuthenticator();
    ConfigurationAuthenticator(const ConfigurationAuthenticator&) = delete;
    ConfigurationAuthenticator& operator=(const ConfigurationAuthenticator&) = delete;

    ConfigurationResult<void> Initialize();
    [[nodiscard]] bool IsInitialized() const noexcept;
    ConfigurationResult<std::string> Sign(std::uint32_t format_version,
        std::string_view metadata, std::string_view payload) const;
    ConfigurationResult<void> Verify(std::uint32_t format_version,
        std::string_view metadata, std::string_view payload, std::string_view tag) const;

private:
    static void Wipe(std::string& value) noexcept;
    std::string CanonicalMessage(std::uint32_t format_version,
        std::string_view metadata, std::string_view payload) const;
    std::string protected_key_path_;
    std::shared_ptr<ConfigurationSecretProtector> protector_;
    mutable std::mutex mutex_;
    std::string key_;
    bool initialized_{false};
};

} // namespace GPlatform::Configuration
