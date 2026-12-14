#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace GPlatform::Core
{
    enum class ConfigurationValueType
    {
        String,
        Integer,
        Number,
        Boolean,
        Enumeration
    };

    struct ConfigurationSettingDefinition
    {
        std::string key;
        ConfigurationValueType type = ConfigurationValueType::String;
        std::string defaultValue;
        std::optional<double> minimum;
        std::optional<double> maximum;
        std::size_t minLength = 0;
        std::size_t maxLength = static_cast<std::size_t>(-1);
        std::vector<std::string> allowedValues;
        bool required = false;
        std::string description;
    };

    // If triggerKey has one of triggerValues, dependentKey must exist and,
    // when allowedValues is non-empty, its value must belong to that set.
    // forbiddenValues can express mutually exclusive settings.
    struct ConfigurationDependencyRule
    {
        std::string triggerKey;
        std::vector<std::string> triggerValues;
        std::string dependentKey;
        std::vector<std::string> allowedValues;
        std::vector<std::string> forbiddenValues;
        std::string message;
    };

    struct ConfigurationValidationIssue
    {
        std::string key;
        std::string message;
        std::string value;
        std::string code;
    };

    class ConfigurationSchema final
    {
    public:
        [[nodiscard]] bool Register(ConfigurationSettingDefinition definition, std::string* error = nullptr);
        [[nodiscard]] bool AddDependency(ConfigurationDependencyRule rule, std::string* error = nullptr);
        [[nodiscard]] const ConfigurationSettingDefinition* Find(std::string_view key) const;
        [[nodiscard]] bool ValidateValue(std::string_view key, std::string_view value,
            std::string* error = nullptr) const;
        [[nodiscard]] bool Validate(const std::unordered_map<std::string, std::string>& values,
            std::vector<ConfigurationValidationIssue>& issues) const;
        [[nodiscard]] std::size_t Count() const noexcept { return m_definitions.size(); }
        [[nodiscard]] const std::unordered_map<std::string, ConfigurationSettingDefinition>& Definitions() const noexcept
        { return m_definitions; }
        [[nodiscard]] const std::vector<ConfigurationDependencyRule>& Dependencies() const noexcept
        { return m_dependencies; }

    private:
        std::unordered_map<std::string, ConfigurationSettingDefinition> m_definitions;
        std::vector<ConfigurationDependencyRule> m_dependencies;
    };

    class Configuration final
    {
    public:
        [[nodiscard]] bool Load(const std::filesystem::path& path);
        [[nodiscard]] bool Save(const std::filesystem::path& path) const;
        [[nodiscard]] bool Set(std::string key, std::string value);
        // Applies several related changes as one transaction. No value is
        // committed unless all type, range, required-field and dependency checks pass.
        [[nodiscard]] bool SetMany(const std::unordered_map<std::string, std::string>& values,
            std::vector<ConfigurationValidationIssue>* issues = nullptr);
        [[nodiscard]] std::string Get(std::string_view key, std::string fallback = {}) const;
        [[nodiscard]] int GetInt(std::string_view key, int fallback) const;
        [[nodiscard]] bool GetBool(std::string_view key, bool fallback) const;
        [[nodiscard]] bool Contains(std::string_view key) const;
        [[nodiscard]] bool AttachSchema(std::shared_ptr<const ConfigurationSchema> schema,
            bool applyDefaults = true, std::vector<ConfigurationValidationIssue>* issues = nullptr);
        [[nodiscard]] bool ApplyDefaults();
        [[nodiscard]] bool Validate(std::vector<ConfigurationValidationIssue>& issues) const;
        [[nodiscard]] std::shared_ptr<const ConfigurationSchema> GetSchema() const noexcept { return m_schema; }
        void Clear() noexcept { m_values.clear(); }
        [[nodiscard]] std::size_t Count() const noexcept { return m_values.size(); }

    private:
        std::unordered_map<std::string, std::string> m_values;
        std::shared_ptr<const ConfigurationSchema> m_schema;
    };
}
