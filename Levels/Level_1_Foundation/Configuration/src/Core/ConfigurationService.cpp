#include "GPlatform/Configuration/ConfigurationService.hpp"
#include <vector>
#include <limits>
#include <utility>

namespace GPlatform::Configuration {
namespace {
std::string Key(const ConfigurationPath& path) { return path.ToString(); }
}

ConfigurationService::ConfigurationService(std::shared_ptr<ConfigurationStore> store)
    : store_(std::move(store)) {}

ConfigurationResult<void> ConfigurationService::Define(ConfigurationRule rule) {
    auto path = rule.path;
    auto defaultValue = rule.default_value;
    auto added = schema_.AddRule(std::move(rule));
    if (!added) return added;
    if (defaultValue) return Set(path, *defaultValue);
    return {};
}

ConfigurationResult<void> ConfigurationService::Set(const ConfigurationPath& path, ConfigurationValue value) {
    if (path.Empty()) {
        return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidPath, "Empty configuration path");
    }
    auto transaction = BeginTransaction();
    transaction.Set(Key(path), std::move(value));
    return Commit(transaction);
}

ConfigurationTransaction ConfigurationService::BeginTransaction() const {
    std::lock_guard lock(mutex_);
    return ConfigurationTransaction(state_.revision);
}

std::optional<ConfigurationValue> ConfigurationService::Get(const ConfigurationPath& path) const {
    std::lock_guard lock(mutex_);
    const auto found = state_.values.find(Key(path));
    return found == state_.values.end() ? std::nullopt : std::optional<ConfigurationValue>(found->second);
}

ConfigurationResult<void> ConfigurationService::Commit(ConfigurationTransaction& transaction) {
    return CommitInternal(transaction, nullptr);
}

ConfigurationResult<void> ConfigurationService::CommitInternal(
    ConfigurationTransaction& transaction, std::vector<ConfigurationChangedEvent>* deferredEvents) {
    ConfigurationSnapshot next;
    std::vector<ConfigurationChangedEvent> events;
    {
        std::lock_guard lock(mutex_);
        if (transaction.Committed()) {
            return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Conflict, "Transaction already committed");
        }
        if (transaction.BaseRevision() != state_.revision) {
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Conflict, "Configuration changed after this transaction began");
        }
        next = state_;
        for (const auto& [key, value] : transaction.Writes()) {
            auto parsed = ConfigurationPath::Parse(key);
            if (!parsed) return parsed.Error();
            const auto old = next.values.find(key);
            ConfigurationValue previous = old == next.values.end() ? ConfigurationValue{} : old->second;
            if (value.IsNull()) {
                next.values.erase(key);
                next.value_sources.erase(key);
            } else {
                next.values.insert_or_assign(key, value);
                next.value_sources.insert_or_assign(key, "runtime");
            }
            events.push_back({key, std::move(previous), value, next.revision + 1});
        }
        auto valid = validator_.Validate(next.values, schema_);
        if (!valid) {
            ++diagnostics_.rejected_updates;
            diagnostics_.last_error = valid.Error().message;
            return valid;
        }
        ++next.revision;
        state_ = next;
        transaction.MarkCommitted();
        diagnostics_.key_count = state_.values.size();
    }
    if (deferredEvents) *deferredEvents = std::move(events);
    else for (const auto& event : events) watcher_.Notify(event);
    return {};
}

bool ConfigurationService::QueueProfileEvents(std::vector<ConfigurationChangedEvent> events) {
    std::lock_guard lock(profile_event_mutex_);
    for (auto& event : events) pending_profile_events_.push_back(std::move(event));
    if (dispatching_profile_events_) return false;
    dispatching_profile_events_ = true;
    return true;
}

void ConfigurationService::DrainProfileEvents() {
    for (;;) {
        std::optional<ConfigurationChangedEvent> event;
        {
            std::lock_guard lock(profile_event_mutex_);
            if (pending_profile_events_.empty()) {
                dispatching_profile_events_ = false;
                return;
            }
            event.emplace(std::move(pending_profile_events_.front()));
            pending_profile_events_.erase(pending_profile_events_.begin());
        }
        watcher_.Notify(*event);
    }
}

ConfigurationResult<void> ConfigurationService::RegisterMigration(
    unsigned fromVersion, std::function<ConfigurationResult<void>(ConfigurationSnapshot&)> migration) {
    std::lock_guard lock(lifecycle_mutex_);
    return migrations_.Register(fromVersion, std::move(migration));
}

ConfigurationResult<void> ConfigurationService::SetCurrentFormatVersion(unsigned version) {
    if (version == 0) {
        return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,
                                                    "Configuration format version must be positive");
    }
    std::lock_guard lock(lifecycle_mutex_);
    if (version < current_format_version_) {
        return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,
                                                    "Configuration format version cannot move backwards");
    }
    current_format_version_ = version;
    return {};
}

ConfigurationResult<void> ConfigurationService::RegisterProfile(ConfigurationProfile profile) {
    std::lock_guard lock(lifecycle_mutex_);
    return profiles_.Put(std::move(profile));
}

ConfigurationResult<void> ConfigurationService::ActivateProfile(const std::string& name) {
    std::unique_lock activationLock(profile_activation_mutex_);
    ConfigurationValue::Object values;
    std::vector<std::string> previousKeys;
    {
        std::lock_guard lifecycleLock(lifecycle_mutex_);
        const auto* selected = profiles_.Find(name);
        if (!selected) {
            return ConfigurationResult<void>::Failure(ConfigurationErrorCode::NotFound,
                                                        "Configuration profile was not found: " + name);
        }
        values = selected->values;
        previousKeys = active_profile_keys_;
    }

    auto transaction = BeginTransaction();
    for (const auto& key : previousKeys) transaction.Set(key, ConfigurationValue{});
    std::vector<std::string> newKeys;
    newKeys.reserve(values.size());
    for (const auto& [key, value] : values) {
        transaction.Set(key, value);
        newKeys.push_back(key);
    }
    std::vector<ConfigurationChangedEvent> deferredEvents;
    auto committed = CommitInternal(transaction, &deferredEvents);
    if (!committed) return committed;
    {
        std::lock_guard stateLock(mutex_);
        state_.active_profile = name;
        for (const auto& key : newKeys)
            state_.value_sources.insert_or_assign(key, "profile:" + name);
    }
    {
        std::lock_guard lifecycleLock(lifecycle_mutex_);
        active_profile_ = name;
        active_profile_keys_ = std::move(newKeys);
    }
    const bool shouldDrainEvents = QueueProfileEvents(std::move(deferredEvents));
    activationLock.unlock();
    if (shouldDrainEvents) DrainProfileEvents();
    return {};
}

void ConfigurationService::AddProviderLayer(const ConfigurationProvider& provider) {
    std::lock_guard lock(lifecycle_mutex_);
    resolver_.AddLayer(provider);
}

std::optional<ConfigurationResolution> ConfigurationService::ResolveWithProvenance(const std::string& key) const {
    ConfigurationResolver resolverSnapshot;
    {
        std::lock_guard lock(lifecycle_mutex_);
        resolverSnapshot = resolver_;
    }
    if (auto resolved = resolverSnapshot.ResolveWithProvenance(key)) return resolved;
    auto path = ConfigurationPath::Parse(key);
    if (!path) return std::nullopt;
    std::lock_guard lock(mutex_);
    const auto found = state_.values.find(key);
    if (found == state_.values.end()) return std::nullopt;
    const auto source = state_.value_sources.find(key);
    return ConfigurationResolution{found->second,
        source == state_.value_sources.end() ? "snapshot:unspecified" : "snapshot:" + source->second};
}

std::optional<ConfigurationValue> ConfigurationService::Resolve(const std::string& key) const {
    auto resolved = ResolveWithProvenance(key);
    return resolved ? std::optional<ConfigurationValue>(std::move(resolved->value)) : std::nullopt;
}

ConfigurationResult<void> ConfigurationService::Load() {
    if (!store_) {
        return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Unsupported,
                                                    "No configuration store is attached");
    }
    auto loaded = store_->Load();
    if (!loaded) return loaded.Error();

    ConfigurationSnapshot candidate = std::move(loaded.Value());
    const unsigned loadedFormatVersion = candidate.format_version;
    // Version zero is reserved for pre-service configuration files. The store
    // has already decoded their legacy representation into typed values; start
    // the registered migration chain at the first supported snapshot version.
    if (candidate.format_version == 0) candidate.format_version = 1;
    unsigned targetVersion{};
    ConfigurationMigration migrations;
    {
        std::lock_guard lock(lifecycle_mutex_);
        targetVersion = current_format_version_;
        migrations = migrations_;
    }
    if (candidate.format_version > targetVersion) {
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::Unsupported, "Persisted configuration format is newer than this service supports");
    }
    auto migrated = migrations.Migrate(candidate.format_version, targetVersion, candidate);
    if (!migrated) return migrated;
    auto valid = validator_.Validate(candidate.values, schema_);
    if (!valid) return valid;

    {
        std::lock_guard lock(mutex_);
        if (candidate.revision < state_.revision) {
            return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Conflict,
                                                        "Loaded configuration snapshot is older than in-memory state");
        }
        if (candidate.format_version != loadedFormatVersion) {
            if (candidate.revision == std::numeric_limits<std::uint64_t>::max()) {
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::InvalidArgument, "Cannot advance revision after migration: revision overflow");
            }
            ++candidate.revision;
            auto persisted = store_->Save(candidate);
            if (!persisted) return persisted;
        }
        state_ = std::move(candidate);
        diagnostics_.key_count = state_.values.size();
        {
            std::lock_guard lifecycleLock(lifecycle_mutex_);
            active_profile_ = state_.active_profile;
            active_profile_keys_.clear();
            const auto expectedSource = "profile:" + active_profile_;
            for (const auto& [key, source] : state_.value_sources)
                if (!active_profile_.empty() && source == expectedSource)
                    active_profile_keys_.push_back(key);
        }
    }
    return {};
}

ConfigurationResult<void> ConfigurationService::Save() {
    if (!store_) {
        return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Unsupported,
                                                    "No configuration store is attached");
    }
    return store_->Save(Snapshot());
}

ConfigurationSnapshot ConfigurationService::Snapshot() const {
    std::lock_guard lock(mutex_);
    return state_;
}

ConfigurationDiagnostics ConfigurationService::Diagnostics() const {
    std::lock_guard lock(mutex_);
    return diagnostics_;
}
}
