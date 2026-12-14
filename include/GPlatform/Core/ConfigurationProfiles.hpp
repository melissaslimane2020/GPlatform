#pragma once

#include "GPlatform/Core/Configuration.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace GPlatform::Core
{
    enum class ConfigurationProfile
    {
        Development,
        Production,
        Editor,
        Player
    };

    class ConfigurationProfileManager final
    {
    public:
        [[nodiscard]] static bool Parse(std::string_view name, ConfigurationProfile& profile) noexcept;
        [[nodiscard]] static const char* Name(ConfigurationProfile profile) noexcept;
        [[nodiscard]] static ConfigurationProfile Resolve(std::string_view requested,
            ConfigurationProfile fallback = ConfigurationProfile::Editor) noexcept;

        // Loads Profiles/<Profile>.cfg transactionally on top of the supplied
        // configuration. Missing or invalid profile files are reported, never ignored.
        [[nodiscard]] static bool Load(ConfigurationProfile profile,
            const std::filesystem::path& profilesDirectory,
            Configuration& configuration,
            std::vector<ConfigurationValidationIssue>* issues = nullptr);
    };
}
