#pragma once
#include "ConfigurationContext.hpp"
#include "ConfigurationDiagnostics.hpp"
#include "ConfigurationSchema.hpp"
#include "ConfigurationSnapshot.hpp"
#include "ConfigurationStore.hpp"
#include "ConfigurationTransaction.hpp"
#include "ConfigurationValidator.hpp"
#include "ConfigurationWatcher.hpp"
#include <memory>
#include <mutex>
#include <optional>
namespace GPlatform::Configuration {
class ConfigurationService {
    mutable std::mutex mutex_;
    ConfigurationSnapshot state_;
    ConfigurationSchema schema_;
    ConfigurationValidator validator_;
    std::shared_ptr<ConfigurationStore> store_;
    ConfigurationWatcher watcher_;
    ConfigurationDiagnostics diagnostics_;

public:
    explicit ConfigurationService(std::shared_ptr<ConfigurationStore> store = {});
    ConfigurationResult<void> Define(ConfigurationRule rule);
    ConfigurationResult<void> Set(const ConfigurationPath&, ConfigurationValue);
    std::optional<ConfigurationValue> Get(const ConfigurationPath&) const;
    ConfigurationTransaction BeginTransaction() const;
    ConfigurationResult<void> Commit(ConfigurationTransaction&);
    ConfigurationResult<void> Load();
    ConfigurationResult<void> Save();
    ConfigurationSnapshot Snapshot() const;
    ConfigurationWatcher& Watcher() noexcept { return watcher_; }
    ConfigurationDiagnostics Diagnostics() const;
};
}
