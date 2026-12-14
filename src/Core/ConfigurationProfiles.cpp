#include "GPlatform/Core/ConfigurationProfiles.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <utility>

namespace GPlatform::Core
{
    namespace
    {
        std::string Normalize(std::string_view value)
        {
            std::string result(value);
            std::transform(result.begin(), result.end(), result.begin(),
                [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
            return result;
        }
    }

    bool ConfigurationProfileManager::Parse(std::string_view name,
        ConfigurationProfile& profile)
    {
        const auto normalized = Normalize(name);
        if (normalized == "development") profile = ConfigurationProfile::Development;
        else if (normalized == "production") profile = ConfigurationProfile::Production;
        else if (normalized == "editor") profile = ConfigurationProfile::Editor;
        else if (normalized == "player") profile = ConfigurationProfile::Player;
        else return false;
        return true;
    }

    const char* ConfigurationProfileManager::Name(ConfigurationProfile profile) noexcept
    {
        switch (profile)
        {
        case ConfigurationProfile::Development: return "Development";
        case ConfigurationProfile::Production: return "Production";
        case ConfigurationProfile::Editor: return "Editor";
        case ConfigurationProfile::Player: return "Player";
        }
        return "Editor";
    }

    ConfigurationProfile ConfigurationProfileManager::Resolve(std::string_view requested,
        ConfigurationProfile fallback)
    {
        ConfigurationProfile profile{};
        return Parse(requested, profile) ? profile : fallback;
    }

    bool ConfigurationProfileManager::Load(ConfigurationProfile profile,
        const std::filesystem::path& profilesDirectory,
        Configuration& configuration,
        std::vector<ConfigurationValidationIssue>* issues)
    {
        Configuration candidate = configuration;
        const auto path = profilesDirectory / (std::string(Name(profile)) + ".cfg");
        if (!candidate.Load(path, issues))
            return false;
        configuration = std::move(candidate);
        return true;
    }
}
