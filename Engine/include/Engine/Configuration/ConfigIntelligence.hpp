#pragma once
#include "Engine/Core/Error.hpp"
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace Engine {
using ConfigValue = std::variant<bool, std::int64_t, double, std::string>;

enum class ConfigScope : std::uint8_t {
    Defaults = 0, Engine = 10, Platform = 20, Environment = 30,
    Project = 40, Profile = 50, User = 60, Session = 70, Runtime = 80
};

struct ConfigContext {
    std::string platform;
    std::string build_type;
    std::string environment;
    std::string project;
    std::string profile;
};

struct ConfigSelector {
    std::string platform, build_type, environment, project, profile;
    bool matches(const ConfigContext&) const noexcept;
    std::size_t specificity() const noexcept;
};

struct ConfigSetting {
    std::string key;
    ConfigValue default_value;
    std::optional<double> minimum;
    std::optional<double> maximum;
    std::vector<std::string> choices;
    bool sensitive{false};
};

struct ConfigLayer {
    std::string name;
    ConfigScope scope{ConfigScope::Engine};
    ConfigSelector selector;
    std::map<std::string, ConfigValue, std::less<>> values;
};

struct ConfigOrigin {
    std::string layer;
    ConfigScope scope{ConfigScope::Defaults};
    std::size_t specificity{0};
    bool sensitive{false};
};

struct ConfigSnapshot {
    std::map<std::string, ConfigValue, std::less<>> values;
    std::map<std::string, ConfigOrigin, std::less<>> origins;
    std::uint64_t generation{0};
};

struct ConfigExplanation {
    std::optional<ConfigValue> value;
    ConfigOrigin origin;
    bool redacted{false};
};

class ConfigIntelligence {
public:
    // Validators must be pure, bounded, and must not call back into this manager.\n    using CrossValidator = std::function<Result<void>(const ConfigSnapshot&)>;
    Result<void> register_setting(ConfigSetting setting);
    Result<void> add_layer(ConfigLayer layer);
    Result<void> add_validator(CrossValidator validator);
    Result<ConfigSnapshot> resolve(const ConfigContext& context) const;
    Result<void> validate_candidate(const ConfigSnapshot& candidate) const;
    Result<ConfigExplanation> explain(const ConfigSnapshot&, std::string_view key) const;
    std::size_t setting_count() const;
    std::size_t layer_count() const;
private:
    static Result<void> validate_value(const ConfigSetting&, const ConfigValue&);
    mutable std::shared_mutex mutex_;
    std::map<std::string, ConfigSetting, std::less<>> settings_;
    std::vector<ConfigLayer> layers_;
    std::vector<CrossValidator> validators_;
    std::uint64_t generation_{0};
};
} // namespace Engine
