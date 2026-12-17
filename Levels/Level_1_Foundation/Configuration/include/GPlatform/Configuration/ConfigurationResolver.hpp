#pragma once
#include "ConfigurationProvider.hpp"
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Configuration {
struct ConfigurationResolution {
    ConfigurationValue value;
    std::string source;
};

class ConfigurationResolver {
    std::vector<const ConfigurationProvider*> layers_;

public:
    void AddLayer(const ConfigurationProvider& provider) {
        layers_.push_back(&provider);
    }

    std::optional<ConfigurationResolution> ResolveWithProvenance(const std::string& key) const {
        for (auto layer = layers_.rbegin(); layer != layers_.rend(); ++layer) {
            if (auto value = (*layer)->Get(key)) {
                auto source = (*layer)->SourceName();
                if (source.empty()) source = "unnamed-provider";
                return ConfigurationResolution{std::move(*value), "provider:" + source};
            }
        }
        return std::nullopt;
    }

    std::optional<ConfigurationValue> Resolve(const std::string& key) const {
        auto resolved = ResolveWithProvenance(key);
        return resolved ? std::optional<ConfigurationValue>(std::move(resolved->value)) : std::nullopt;
    }
};
}
