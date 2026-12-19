#pragma once
#include "ConfigurationValue.hpp"
#include "ConfigurationSecretValue.hpp"
#include <cstdint>
#include <map>
#include <string>
#include <utility>

namespace GPlatform::Configuration {

class ConfigurationTransaction {
public:
    struct WriteOperation {
        enum class Kind {
            Set,
            Erase
        };

        Kind kind{Kind::Set};
        ConfigurationValue value{};

        static WriteOperation Set(ConfigurationValue value) {
            return WriteOperation{Kind::Set, std::move(value)};
        }

        static WriteOperation Erase() {
            return WriteOperation{Kind::Erase, ConfigurationValue{}};
        }
    };

private:
    std::map<std::string, WriteOperation, std::less<>> writes_;
    std::uint64_t base_revision_{0};
    bool committed_{false};

public:
    ConfigurationTransaction() = default;
    explicit ConfigurationTransaction(std::uint64_t baseRevision) : base_revision_(baseRevision) {}

    ~ConfigurationTransaction() {
        for (auto& [key, operation] : writes_) {
            (void)key;
            ConfigurationSecretValue::SecureErase(operation.value);
        }
    }

    void Set(std::string key, ConfigurationValue value) {
        const auto existing = writes_.find(key);
        if (existing != writes_.end())
            ConfigurationSecretValue::SecureErase(existing->second.value);
        writes_.insert_or_assign(std::move(key), WriteOperation::Set(std::move(value)));
    }

    void Erase(std::string key) {
        const auto existing = writes_.find(key);
        if (existing != writes_.end())
            ConfigurationSecretValue::SecureErase(existing->second.value);
        writes_.insert_or_assign(std::move(key), WriteOperation::Erase());
    }

    const auto& Writes() const noexcept { return writes_; }
    std::uint64_t BaseRevision() const noexcept { return base_revision_; }
    bool Committed() const noexcept { return committed_; }
    void MarkCommitted() noexcept { committed_ = true; }
};

}
