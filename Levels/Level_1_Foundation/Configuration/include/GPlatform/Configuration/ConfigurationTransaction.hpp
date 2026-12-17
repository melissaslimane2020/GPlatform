#pragma once
#include "ConfigurationValue.hpp"
#include <cstdint>
#include <map>
#include <string>
#include <utility>
namespace GPlatform::Configuration {
class ConfigurationTransaction {
    std::map<std::string, ConfigurationValue, std::less<>> writes_;
    std::uint64_t base_revision_{0};
    bool committed_{false};

public:
    ConfigurationTransaction() = default;
    explicit ConfigurationTransaction(std::uint64_t baseRevision) : base_revision_(baseRevision) {}

    void Set(std::string key, ConfigurationValue value) {
        writes_.insert_or_assign(std::move(key), std::move(value));
    }
    void Erase(std::string key) {
        writes_.insert_or_assign(std::move(key), ConfigurationValue{});
    }
    const auto& Writes() const noexcept { return writes_; }
    std::uint64_t BaseRevision() const noexcept { return base_revision_; }
    bool Committed() const noexcept { return committed_; }
    void MarkCommitted() noexcept { committed_ = true; }
};
}
