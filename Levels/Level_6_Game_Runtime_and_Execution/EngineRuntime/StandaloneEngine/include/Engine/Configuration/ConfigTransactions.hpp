#pragma once
#include "Engine/Configuration/ConfigIntelligence.hpp"
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>

namespace Engine {
class ConfigTransactionManager;

class ConfigTransaction {
public:
    ConfigTransaction() = default;
    ConfigTransaction(const ConfigTransaction&) = delete;
    ConfigTransaction& operator=(const ConfigTransaction&) = delete;
    ConfigTransaction(ConfigTransaction&& other) noexcept;
    ConfigTransaction& operator=(ConfigTransaction&& other) noexcept;
    ~ConfigTransaction() = default;

    Result<void> set(std::string_view key, ConfigValue value);
    Result<ConfigValue> get(std::string_view key) const;
    const ConfigSnapshot& preview() const noexcept { return working_; }
    std::uint64_t base_revision() const noexcept { return base_revision_; }
    bool active() const noexcept { return manager_ != nullptr && active_; }
    Result<std::uint64_t> commit();
    void rollback() noexcept;

private:
    friend class ConfigTransactionManager;
    ConfigTransaction(ConfigTransactionManager* manager, ConfigSnapshot snapshot,
                      std::uint64_t revision);
    ConfigTransactionManager* manager_{nullptr};
    ConfigSnapshot working_;
    std::uint64_t base_revision_{0};
    bool active_{false};
};

class ConfigTransactionManager {
public:
    ConfigTransactionManager(ConfigIntelligence& intelligence, ConfigSnapshot initial);
    ConfigTransactionManager(const ConfigTransactionManager&) = delete;
    ConfigTransactionManager& operator=(const ConfigTransactionManager&) = delete;

    Result<ConfigTransaction> begin();
    std::shared_ptr<const ConfigSnapshot> snapshot() const noexcept;
    std::uint64_t revision() const noexcept;

private:
    struct PublishedState {
        ConfigSnapshot snapshot;
        std::uint64_t revision{0};
    };
    friend class ConfigTransaction;
    Result<std::uint64_t> commit(ConfigTransaction& transaction);
    ConfigIntelligence& intelligence_;
    mutable std::mutex commit_mutex_;
    std::atomic<std::shared_ptr<const PublishedState>> published_;
};
} // namespace Engine
