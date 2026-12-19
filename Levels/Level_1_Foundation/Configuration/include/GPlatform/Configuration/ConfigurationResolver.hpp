#pragma once
#include "ConfigurationProvider.hpp"
#include "ConfigurationPath.hpp"
#include <algorithm>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Configuration {
struct ConfigurationResolution {
    ConfigurationValue value;
    std::string source;
    std::uint64_t schema_revision{0};
    std::uint64_t policy_revision{0};
};

class ConfigurationResolver {
    struct LayerEntry {
        std::string identity;
        std::string scope;
        int priority{};
        std::uint64_t sequence{};
        std::shared_ptr<const ConfigurationProvider> provider;
    };
    mutable std::mutex mutex_;
    std::vector<LayerEntry> layers_;
    std::uint64_t next_sequence_{0};
    std::uint64_t policy_revision_{0};

    static bool MatchesScope(const std::string& key, const std::string& scope) {
        if (scope == "global") return true;
        return key == scope || (key.size() > scope.size() &&
            key.compare(0, scope.size(), scope) == 0 && key[scope.size()] == '.');
    }
public:
    ConfigurationResolver() = default;
    ConfigurationResolver(const ConfigurationResolver&) = delete;
    ConfigurationResolver& operator=(const ConfigurationResolver&) = delete;

    bool AddLayer(std::shared_ptr<const ConfigurationProvider> provider,
                  int priority = 0, std::string scope = "global") {
        if (!provider || scope.empty()) return false;
        if (scope != "global" && !ConfigurationPath::Parse(scope)) return false;
        const auto identity = provider->SourceName();
        if (identity.empty() || identity.find_first_not_of(" \t\r\n") == std::string::npos)
            return false;
        std::lock_guard lock(mutex_);
        if (std::any_of(layers_.begin(), layers_.end(),
            [&](const LayerEntry& entry) { return entry.identity == identity; })) return false;
        layers_.push_back(LayerEntry{identity, std::move(scope), priority,
                                     next_sequence_++, std::move(provider)});
        ++policy_revision_;
        std::stable_sort(layers_.begin(), layers_.end(),
            [](const LayerEntry& left, const LayerEntry& right) {
                if (left.priority != right.priority) return left.priority < right.priority;
                return left.sequence < right.sequence;
            });
        return true;
    }

    bool RemoveLayer(const std::string& identity) {
        if (identity.empty()) return false;
        std::shared_ptr<const ConfigurationProvider> retired;
        {
            std::lock_guard lock(mutex_);
            const auto found = std::find_if(layers_.begin(), layers_.end(),
                [&](const LayerEntry& entry) { return entry.identity == identity; });
            if (found == layers_.end()) return false;
            retired = std::move(found->provider);
            layers_.erase(found);
            ++policy_revision_;
        }
        // Provider destruction is user-defined code; never run it under resolver locks.
        retired.reset();
        return true;
    }

    std::uint64_t Revision() const {
        std::lock_guard lock(mutex_);
        return policy_revision_;
    }

    std::size_t LayerCount() const {
        std::lock_guard lock(mutex_);
        return layers_.size();
    }

    std::optional<ConfigurationResolution> ResolveWithProvenance(const std::string& key) const {
        std::vector<LayerEntry> snapshot;
        std::uint64_t policyRevision{};
        {
            std::lock_guard lock(mutex_);
            snapshot = layers_;
            policyRevision = policy_revision_;
        }
        for (auto layer = snapshot.rbegin(); layer != snapshot.rend(); ++layer) {
            if (layer->scope != "global" &&
                !(key == layer->scope || (key.size() > layer->scope.size() &&
                  key.compare(0, layer->scope.size(), layer->scope) == 0 &&
                  key[layer->scope.size()] == '.'))) continue;
            if (auto value = layer->provider->Get(key))
                return ConfigurationResolution{std::move(*value), "provider:" + layer->identity, 0, policyRevision};
        }
        return std::nullopt;
    }

    std::optional<ConfigurationValue> Resolve(const std::string& key) const {
        auto resolved = ResolveWithProvenance(key);
        return resolved ? std::optional<ConfigurationValue>(std::move(resolved->value))
                        : std::nullopt;
    }
};
}
