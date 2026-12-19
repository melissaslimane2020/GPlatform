#pragma once

#include "ConfigurationValue.hpp"

#include <string>
#include <type_traits>
#include <utility>
#include <variant>

namespace GPlatform::Configuration {

class ConfigurationService;

// A secret returned by an authorized read. It deliberately cannot be copied,
// serialized as a ConfigurationValue, or rendered as plaintext through ToString.
// Call Reveal() only at the exact point where the authorized caller must consume
// the underlying value. The owned copy is wiped when this object is destroyed.
class ConfigurationSecretValue final {
    ConfigurationValue value_;

    explicit ConfigurationSecretValue(ConfigurationValue value)
        : value_(std::move(value)) {}

    static void Wipe(ConfigurationValue& value) noexcept {
        std::visit([](auto& item) noexcept {
            using T = std::decay_t<decltype(item)>;
            if constexpr (std::is_same_v<T, std::string>) {
                volatile unsigned char* bytes =
                    item.empty() ? nullptr : reinterpret_cast<volatile unsigned char*>(item.data());
                for (std::size_t i = 0; i < item.size(); ++i) bytes[i] = 0;
                item.clear();
            } else if constexpr (std::is_same_v<T, ConfigurationValue::Array>) {
                for (auto& child : item) Wipe(child);
                item.clear();
            } else if constexpr (std::is_same_v<T, ConfigurationValue::Object>) {
                for (auto& entry : item) Wipe(entry.second);
                item.clear();
            }
        }, value.Data());
        value = ConfigurationValue{};
    }

    friend class ConfigurationService;

public:
    ConfigurationSecretValue(const ConfigurationSecretValue&) = delete;
    ConfigurationSecretValue& operator=(const ConfigurationSecretValue&) = delete;

    ConfigurationSecretValue(ConfigurationSecretValue&& other) noexcept
        : value_(std::move(other.value_)) {
        Wipe(other.value_);
    }

    ConfigurationSecretValue& operator=(ConfigurationSecretValue&& other) noexcept {
        if (this != &other) {
            Wipe(value_);
            value_ = std::move(other.value_);
            Wipe(other.value_);
        }
        return *this;
    }

    ~ConfigurationSecretValue() { Wipe(value_); }

    // Explicit disclosure boundary. The caller must already have passed the
    // service's secret-read authorization check.
    const ConfigurationValue& Reveal() const noexcept { return value_; }

    // Safe for diagnostics, logging, formatting, and accidental stringification.
    std::string ToString() const { return "[REDACTED]"; }
    std::string TypeName() const { return value_.TypeName(); }

    // Wipes an owned temporary value before it is replaced or released.
    static void SecureErase(ConfigurationValue& value) noexcept { Wipe(value); }
};

} // namespace GPlatform::Configuration
