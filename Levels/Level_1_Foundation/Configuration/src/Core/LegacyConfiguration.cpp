#include "GPlatform/Core/Configuration.hpp"
#include "GPlatform/Core/AtomicConfigurationStore.hpp"
#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Core/ConfigurationSecurity.hpp"

#include <algorithm>
#include <charconv>
#include <cerrno>
#include <cmath>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <string>
#include <system_error>
#include <utility>

namespace GPlatform::Core
{
    namespace
    {
        std::string Trim(std::string value)
        {
            const auto first = value.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) return {};
            const auto last = value.find_last_not_of(" \t\r\n");
            return value.substr(first, last - first + 1);
        }

        std::string Lower(std::string value)
        {
            for (auto& character : value)
                character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
            return value;
        }

        bool ParseNumber(std::string_view text, double& value)
        {
            if (text.empty()) return false;
            std::string owned(text);
            char* end = nullptr;
            errno = 0;
            value = std::strtod(owned.c_str(), &end);
            return errno != ERANGE && end == owned.c_str() + owned.size() &&
                end != owned.c_str() && std::isfinite(value);
        }

        void AddIssue(std::vector<ConfigurationValidationIssue>& issues, std::string key,
            std::string value, std::string code, std::string message)
        {
            const auto safeValue = ConfigurationSecurity::Redact(key, value);
            issues.push_back({std::move(key), std::move(message), safeValue, std::move(code)});
        }
    }

    bool ConfigurationSchema::Register(ConfigurationSettingDefinition definition, std::string* error)
    {
        const auto fail = [&](const char* message) {
            if (error) *error = message;
            return false;
        };
        if (definition.key.empty()) return fail("Setting key cannot be empty.");
        if (m_definitions.contains(definition.key)) return fail("Setting key is already registered.");
        if (definition.minimum && definition.maximum && *definition.minimum > *definition.maximum)
            return fail("Minimum constraint cannot exceed maximum constraint.");
        if (definition.minLength > definition.maxLength)
            return fail("Minimum string length cannot exceed maximum string length.");
        if (definition.type == ConfigurationValueType::Enumeration && definition.allowedValues.empty())
            return fail("Enumeration settings must declare at least one allowed value.");
        if (definition.type != ConfigurationValueType::Enumeration && !definition.allowedValues.empty())
            return fail("Allowed values are only valid for enumeration settings.");
        const auto key = definition.key;
        const auto defaultValue = definition.defaultValue;
        m_definitions.emplace(key, std::move(definition));
        std::string validationError;
        if (!ValidateValue(key, defaultValue, &validationError))
        {
            m_definitions.erase(key);
            if (error) *error = "Invalid default value for '" + key + "': " + validationError;
            return false;
        }
        if (error) error->clear();
        return true;
    }

    bool ConfigurationSchema::AddDependency(ConfigurationDependencyRule rule, std::string* error)
    {
        const auto fail = [&](const std::string& message) {
            if (error) *error = message;
            return false;
        };
        if (rule.triggerKey.empty() || rule.dependentKey.empty())
            return fail("Dependency trigger and dependent keys are required.");
        if (rule.triggerKey == rule.dependentKey)
            return fail("A setting cannot depend on itself.");
        if (rule.triggerValues.empty())
            return fail("A dependency must declare at least one trigger value.");
        if (!Find(rule.triggerKey) || !Find(rule.dependentKey))
            return fail("Both dependency settings must be registered before adding the rule.");

        for (const auto& value : rule.triggerValues)
        {
            std::string validationError;
            if (!ValidateValue(rule.triggerKey, value, &validationError))
                return fail("Invalid trigger value for '" + rule.triggerKey + "': " + validationError);
        }
        for (const auto& value : rule.allowedValues)
        {
            std::string validationError;
            if (!ValidateValue(rule.dependentKey, value, &validationError))
                return fail("Invalid allowed dependent value for '" + rule.dependentKey + "': " + validationError);
        }
        for (const auto& value : rule.forbiddenValues)
        {
            std::string validationError;
            if (!ValidateValue(rule.dependentKey, value, &validationError))
                return fail("Invalid forbidden dependent value for '" + rule.dependentKey + "': " + validationError);
            if (std::find(rule.allowedValues.begin(), rule.allowedValues.end(), value) != rule.allowedValues.end())
                return fail("A dependency value cannot be both allowed and forbidden.");
        }
        if (rule.message.empty())
            rule.message = "'" + rule.triggerKey + "' requires a compatible value for '" + rule.dependentKey + "'.";
        m_dependencies.push_back(std::move(rule));
        if (error) error->clear();
        return true;
    }

    const ConfigurationSettingDefinition* ConfigurationSchema::Find(std::string_view key) const
    {
        const auto found = m_definitions.find(std::string(key));
        return found == m_definitions.end() ? nullptr : &found->second;
    }

    bool ConfigurationSchema::ValidateValue(std::string_view key, std::string_view value, std::string* error) const
    {
        const auto fail = [&](const char* message) {
            if (error) *error = message;
            return false;
        };
        const auto* definition = Find(key);
        if (!definition) return true;
        if (value.size() < definition->minLength || value.size() > definition->maxLength)
            return fail("Value length violates the setting constraints.");

        double numericValue = 0.0;
        switch (definition->type)
        {
        case ConfigurationValueType::String:
            break;
        case ConfigurationValueType::Integer:
        {
            long long parsed = 0;
            const auto result = std::from_chars(value.data(), value.data() + value.size(), parsed);
            if (value.empty() || result.ec != std::errc{} || result.ptr != value.data() + value.size())
                return fail("Value must be a valid integer.");
            numericValue = static_cast<double>(parsed);
            break;
        }
        case ConfigurationValueType::Number:
            if (!ParseNumber(value, numericValue)) return fail("Value must be a finite number.");
            break;
        case ConfigurationValueType::Boolean:
        {
            const auto normalized = Lower(std::string(value));
            if (normalized != "true" && normalized != "false" && normalized != "1" &&
                normalized != "0" && normalized != "yes" && normalized != "no" &&
                normalized != "on" && normalized != "off")
                return fail("Value must be a boolean (true/false, 1/0, yes/no, on/off).");
            break;
        }
        case ConfigurationValueType::Enumeration:
            if (std::find(definition->allowedValues.begin(), definition->allowedValues.end(), value) ==
                definition->allowedValues.end())
                return fail("Value is not one of the allowed enumeration values.");
            break;
        }
        if (definition->type == ConfigurationValueType::Integer ||
            definition->type == ConfigurationValueType::Number)
        {
            if (definition->minimum && numericValue < *definition->minimum)
                return fail("Value is below the minimum constraint.");
            if (definition->maximum && numericValue > *definition->maximum)
                return fail("Value exceeds the maximum constraint.");
        }
        if (error) error->clear();
        return true;
    }

    bool ConfigurationSchema::Validate(const std::unordered_map<std::string, std::string>& values,
        std::vector<ConfigurationValidationIssue>& issues) const
    {
        issues.clear();
        for (const auto& [key, definition] : m_definitions)
        {
            const auto found = values.find(key);
            if (found == values.end())
            {
                if (definition.required)
                    AddIssue(issues, key, {}, "required.missing", "Required setting is missing.");
                continue;
            }
            std::string error;
            if (!ValidateValue(key, found->second, &error))
                AddIssue(issues, key, found->second, "value.invalid", std::move(error));
        }

        for (const auto& rule : m_dependencies)
        {
            const auto trigger = values.find(rule.triggerKey);
            if (trigger == values.end() ||
                std::find(rule.triggerValues.begin(), rule.triggerValues.end(), trigger->second) == rule.triggerValues.end())
                continue;

            const auto dependent = values.find(rule.dependentKey);
            if (dependent == values.end())
            {
                AddIssue(issues, rule.dependentKey, {}, "dependency.missing", rule.message);
                continue;
            }
            if (!rule.allowedValues.empty() &&
                std::find(rule.allowedValues.begin(), rule.allowedValues.end(), dependent->second) == rule.allowedValues.end())
            {
                AddIssue(issues, rule.dependentKey, dependent->second, "dependency.value_not_allowed", rule.message);
                continue;
            }
            if (std::find(rule.forbiddenValues.begin(), rule.forbiddenValues.end(), dependent->second) !=
                rule.forbiddenValues.end())
                AddIssue(issues, rule.dependentKey, dependent->second, "dependency.conflict", rule.message);
        }
        return issues.empty();
    }

    bool Configuration::Load(const std::filesystem::path& path,
        std::vector<ConfigurationValidationIssue>* issues)
    {
        const auto previousValues = m_values;
        if (!AtomicConfigurationStore{}.Load(*this, path, nullptr, issues)) return false;

        // Upgrade legacy plaintext secrets immediately after a successful load.
        // This also covers already-current Project.cfg files that do not need a
        // schema migration but still contain credentials from older releases.
        bool containsPlaintextSecret = false;
        {
            std::ifstream persisted(path);
            std::string line;
            while (std::getline(persisted, line))
            {
                line = Trim(std::move(line));
                if (line.empty() || line.front() == '#' || line.front() == ';') continue;
                const auto separator = line.find('=');
                if (separator == std::string::npos) continue;
                const auto key = Trim(line.substr(0, separator));
                const auto value = Trim(line.substr(separator + 1));
                if (ConfigurationSecurity::IsSensitiveKey(key) && !value.starts_with("dpapi:v1:"))
                {
                    containsPlaintextSecret = true;
                    break;
                }
            }
            if (persisted.bad())
            {
                m_values = previousValues;
                if (issues)
                    AddIssue(*issues, path.string(), {}, "security.scan_failed",
                        "Configuration could not be inspected for plaintext secrets.");
                return false;
            }
        }
        if (containsPlaintextSecret && !Save(path, issues))
        {
            m_values = previousValues;
            return false;
        }
        PublishChanges(previousValues);
        return true;
    }

    bool Configuration::LoadDirect(const std::filesystem::path& path,
        std::vector<ConfigurationValidationIssue>* issues)
    {
        if (issues) issues->clear();
        std::ifstream input(path);
        if (!input)
        {
            if (issues) AddIssue(*issues, path.string(), {}, "io.open_failed", "Configuration file could not be opened.");
            return false;
        }
        std::unordered_map<std::string, std::string> parsed;
        std::string line;
        std::size_t lineNumber = 0;
        while (std::getline(input, line))
        {
            ++lineNumber;
            line = Trim(std::move(line));
            if (line.empty() || line.front() == '#' || line.front() == ';') continue;
            const auto separator = line.find('=');
            if (separator == std::string::npos)
            {
                if (issues) AddIssue(*issues, path.string(), line, "parse.missing_separator",
                    "Line " + std::to_string(lineNumber) + " has no '=' separator.");
                return false;
            }
            auto key = Trim(line.substr(0, separator));
            auto value = Trim(line.substr(separator + 1));
            if (key.empty())
            {
                if (issues) AddIssue(*issues, path.string(), line, "parse.empty_key",
                    "Line " + std::to_string(lineNumber) + " has an empty setting key.");
                return false;
            }
            parsed.insert_or_assign(std::move(key), std::move(value));
        }
        if (input.bad())
        {
            if (issues) AddIssue(*issues, path.string(), {}, "io.read_failed", "An I/O error occurred while reading configuration.");
            return false;
        }
        for (auto& [key, value] : parsed)
        {
            if (ConfigurationSecurity::IsSensitiveKey(key) && value.starts_with("dpapi:v1:"))
            {
                std::string plaintext;
                std::string securityError;
                if (!ConfigurationSecurity::UnprotectSecret(value, plaintext, &securityError))
                {
                    if (issues) AddIssue(*issues, key, value, "security.secret_decryption_failed",
                        "A protected configuration secret could not be decrypted for the current Windows user.");
                    return false;
                }
                value = std::move(plaintext);
            }
        }

        auto candidate = m_values;
        for (auto& [key, value] : parsed) candidate.insert_or_assign(key, value);
        if (m_schema)
        {
            std::vector<ConfigurationValidationIssue> localIssues;
            if (!m_schema->Validate(candidate, localIssues))
            {
                if (issues) *issues = std::move(localIssues);
                return false;
            }
        }
        m_values = std::move(candidate);
        return true;
    }

    bool Configuration::Save(const std::filesystem::path& path,
        std::vector<ConfigurationValidationIssue>* issues) const
    {
        if (issues) issues->clear();
        if (m_schema)
        {
            std::vector<ConfigurationValidationIssue> validationIssues;
            if (!m_schema->Validate(m_values, validationIssues))
            {
                if (issues) *issues = std::move(validationIssues);
                return false;
            }
        }

        Configuration protectedSnapshot = *this;
        for (auto& [key, value] : protectedSnapshot.m_values)
        {
            if (!ConfigurationSecurity::IsSensitiveKey(key) || value.starts_with("dpapi:v1:"))
                continue;
            std::string protectedValue;
            std::string securityError;
            if (!ConfigurationSecurity::ProtectSecret(value, protectedValue, &securityError))
            {
                if (issues)
                    AddIssue(*issues, key, value, "security.secret_encryption_failed",
                        "A sensitive configuration value could not be encrypted; the file was not written.");
                return false;
            }
            value = std::move(protectedValue);
        }
        // Validate plaintext against the active schema above. The persisted DPAPI
        // envelope is intentionally longer and must not be checked against the
        // plaintext setting's maxLength constraint by the atomic byte store.
        protectedSnapshot.m_schema.reset();
        return AtomicConfigurationStore{}.Save(protectedSnapshot, path, nullptr, issues);
    }

    bool Configuration::Set(std::string key, std::string value)
    {
        if (key.empty()) return false;
        return SetMany({{std::move(key), std::move(value)}});
    }

    bool Configuration::SetMany(const std::unordered_map<std::string, std::string>& values,
        std::vector<ConfigurationValidationIssue>* issues)
    {
        if (issues) issues->clear();
        auto candidate = m_values;
        for (const auto& [key, value] : values)
        {
            if (key.empty())
            {
                if (issues) AddIssue(*issues, {}, value, "key.empty", "Setting key cannot be empty.");
                return false;
            }
            candidate.insert_or_assign(key, value);
        }
        if (m_schema)
        {
            std::vector<ConfigurationValidationIssue> localIssues;
            if (!m_schema->Validate(candidate, localIssues))
            {
                if (issues) *issues = std::move(localIssues);
                return false;
            }
        }
        const auto previousValues = m_values;
        m_values = std::move(candidate);
        PublishChanges(previousValues);
        return true;
    }

    void Configuration::PublishChanges(
        const std::unordered_map<std::string, std::string>& previousValues)
    {
        std::vector<ConfigurationChange> changes;
        changes.reserve(m_values.size());
        for (const auto& [key, newValue] : m_values)
        {
            const auto previous = previousValues.find(key);
            if (previous == previousValues.end() || previous->second != newValue)
                changes.push_back({key, previous == previousValues.end() ? std::string{} : previous->second, newValue});
        }
        if (changes.empty()) return;
        std::sort(changes.begin(), changes.end(), [](const auto& left, const auto& right) {
            return left.key < right.key;
        });
        ++m_revision;
        if (!m_eventBus) return;
        m_eventBus->Publish(ConfigurationBatchChangedEvent{changes, m_revision});
        for (const auto& change : changes)
            m_eventBus->Publish(ConfigurationChangedEvent{change, m_revision});
    }

    std::string Configuration::Get(std::string_view key, std::string fallback) const
    {
        const auto found = m_values.find(std::string(key));
        return found == m_values.end() ? std::move(fallback) : found->second;
    }

    int Configuration::GetInt(std::string_view key, int fallback) const
    {
        const auto found = m_values.find(std::string(key));
        if (found == m_values.end()) return fallback;
        int value = 0;
        const auto* begin = found->second.data();
        const auto* end = begin + found->second.size();
        const auto result = std::from_chars(begin, end, value);
        return result.ec == std::errc{} && result.ptr == end ? value : fallback;
    }

    bool Configuration::GetBool(std::string_view key, bool fallback) const
    {
        const auto found = m_values.find(std::string(key));
        if (found == m_values.end()) return fallback;
        const std::string value = Lower(found->second);
        if (value == "true" || value == "1" || value == "yes" || value == "on") return true;
        if (value == "false" || value == "0" || value == "no" || value == "off") return false;
        return fallback;
    }

    bool Configuration::Contains(std::string_view key) const
    {
        return m_values.contains(std::string(key));
    }

    bool Configuration::AttachSchema(std::shared_ptr<const ConfigurationSchema> schema,
        bool applyDefaults, std::vector<ConfigurationValidationIssue>* issues)
    {
        if (!schema) return false;
        auto candidate = m_values;
        if (applyDefaults)
            for (const auto& [key, definition] : schema->Definitions())
                candidate.try_emplace(key, definition.defaultValue);
        std::vector<ConfigurationValidationIssue> localIssues;
        if (!schema->Validate(candidate, localIssues))
        {
            if (issues) *issues = std::move(localIssues);
            return false;
        }
        m_values = std::move(candidate);
        m_schema = std::move(schema);
        if (issues) issues->clear();
        return true;
    }

    bool Configuration::ApplyDefaults()
    {
        if (!m_schema) return false;
        auto candidate = m_values;
        for (const auto& [key, definition] : m_schema->Definitions())
            candidate.try_emplace(key, definition.defaultValue);
        std::vector<ConfigurationValidationIssue> issues;
        if (!m_schema->Validate(candidate, issues)) return false;
        m_values = std::move(candidate);
        return true;
    }

    bool Configuration::Validate(std::vector<ConfigurationValidationIssue>& issues) const
    {
        if (!m_schema) { issues.clear(); return true; }
        return m_schema->Validate(m_values, issues);
    }
}
