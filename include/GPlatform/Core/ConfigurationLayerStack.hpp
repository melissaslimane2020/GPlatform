#pragma once

#include "GPlatform/Core/Configuration.hpp"

#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace GPlatform::Core
{
    // Applies configuration sources in increasing precedence. Each operation is
    // transactional: a failed layer leaves the effective configuration unchanged.
    class ConfigurationLayerStack final
    {
    public:
        explicit ConfigurationLayerStack(const Configuration& base) : m_effective(base) {}

        [[nodiscard]] bool ApplyFile(const std::filesystem::path& path,
            std::string sourceName, bool required = true,
            std::vector<ConfigurationValidationIssue>* issues = nullptr)
        {
            Configuration candidate = m_effective;
            if (!candidate.Load(path, issues))
            {
                if (!required && !std::filesystem::exists(path))
                {
                    if (issues) issues->clear();
                    return true;
                }
                return false;
            }
            m_effective = std::move(candidate);
            m_appliedSources.push_back(std::move(sourceName));
            return true;
        }

        // Accepts --key=value and --key value. A repeated key is resolved by
        // its last occurrence, matching conventional command-line semantics.
        [[nodiscard]] bool ApplyCommandLine(const std::vector<std::string>& arguments,
            std::vector<ConfigurationValidationIssue>* issues = nullptr)
        {
            std::unordered_map<std::string, std::string> overrides;
            for (std::size_t i = 0; i < arguments.size(); ++i)
            {
                const auto& argument = arguments[i];
                if (argument.size() < 3 || argument.rfind("--", 0) != 0)
                    return Fail(issues, "command_line.argument", argument,
                        "Command-line settings must use --key=value or --key value.");
                const auto separator = argument.find('=');
                std::string key;
                std::string value;
                if (separator != std::string::npos)
                {
                    key = argument.substr(2, separator - 2);
                    value = argument.substr(separator + 1);
                }
                else
                {
                    key = argument.substr(2);
                    if (i + 1 >= arguments.size() || arguments[i + 1].rfind("--", 0) == 0)
                        return Fail(issues, key, {}, "A command-line setting is missing its value.");
                    value = arguments[++i];
                }
                if (key.empty())
                    return Fail(issues, key, value, "Command-line setting keys cannot be empty.");
                overrides.insert_or_assign(std::move(key), std::move(value));
            }

            Configuration candidate = m_effective;
            if (!candidate.SetMany(overrides, issues)) return false;
            m_effective = std::move(candidate);
            if (!overrides.empty()) m_appliedSources.emplace_back("CommandLine");
            return true;
        }

        [[nodiscard]] const Configuration& Effective() const noexcept { return m_effective; }
        [[nodiscard]] const std::vector<std::string>& AppliedSources() const noexcept { return m_appliedSources; }
        void Commit(Configuration& destination) const { destination = m_effective; }

    private:
        static bool Fail(std::vector<ConfigurationValidationIssue>* issues,
            std::string key, std::string value, std::string message)
        {
            if (issues)
            {
                issues->clear();
                issues->push_back({std::move(key), std::move(message), std::move(value),
                    "layer.command_line_invalid"});
            }
            return false;
        }

        Configuration m_effective;
        std::vector<std::string> m_appliedSources;
    };
}
