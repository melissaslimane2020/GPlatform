#pragma once
#include "ConfigurationProvider.hpp"
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>

namespace GPlatform::Configuration {
class ConfigurationLayer final : public ConfigurationProvider {
public:
    using ValuesMap = std::map<std::string, ConfigurationValue, std::less<>>;
    using ValuesSnapshot = std::shared_ptr<const ValuesMap>;
private:
    const std::string source_name_;
    mutable std::mutex writer_mutex_;
    std::atomic<ValuesSnapshot> values_;
public:
    explicit ConfigurationLayer(std::string sourceName)
        : source_name_(std::move(sourceName)), values_(std::make_shared<const ValuesMap>()) {
        if (source_name_.empty() ||
            source_name_.find_first_not_of(" \\t\\r\\n") == std::string::npos)
            throw std::invalid_argument("ConfigurationLayer requires a non-empty source identity");
    }
    ConfigurationLayer(const ConfigurationLayer&) = delete;
    ConfigurationLayer& operator=(const ConfigurationLayer&) = delete;
    std::string SourceName() const override { return source_name_; }
    ValuesSnapshot Snapshot() const noexcept { return values_.load(std::memory_order_acquire); }
    ValuesMap Values() const { return *Snapshot(); }
    void Set(std::string key, ConfigurationValue value) {
        std::lock_guard lock(writer_mutex_);
        auto next = std::make_shared<ValuesMap>(*values_.load(std::memory_order_acquire));
        next->insert_or_assign(std::move(key), std::move(value));
        values_.store(std::move(next), std::memory_order_release);
    }
    bool Erase(const std::string& key) {
        std::lock_guard lock(writer_mutex_);
        auto next = std::make_shared<ValuesMap>(*values_.load(std::memory_order_acquire));
        if (next->erase(key) == 0) return false;
        values_.store(std::move(next), std::memory_order_release);
        return true;
    }
    std::optional<ConfigurationValue> Get(const std::string& key) const override {
        const auto snapshot = Snapshot();
        const auto found = snapshot->find(key);
        return found == snapshot->end() ? std::nullopt
            : std::optional<ConfigurationValue>(found->second);
    }
};
}
