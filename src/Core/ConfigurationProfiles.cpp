#include "GPlatform/Core/ConfigurationProfiles.hpp"

#include <algorithm>
#include <cctype>
#include <memory>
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

        std::shared_ptr<const ConfigurationSchema> ProfileSchema()
        {
            static const auto schema = []
            {
                auto result = std::make_shared<ConfigurationSchema>();
                const auto registerSetting = [&](ConfigurationSettingDefinition definition)
                {
                    return result->Register(std::move(definition));
                };

                ConfigurationSettingDefinition profile;
                profile.key = "runtime.profile";
                profile.type = ConfigurationValueType::Enumeration;
                profile.defaultValue = "Editor";
                profile.allowedValues = {"Development", "Production", "Editor", "Player"};
                if (!registerSetting(std::move(profile))) return std::shared_ptr<const ConfigurationSchema>{};

                ConfigurationSettingDefinition vsync;
                vsync.key = "renderer.vsync";
                vsync.type = ConfigurationValueType::Boolean;
                vsync.defaultValue = "true";
                if (!registerSetting(std::move(vsync))) return std::shared_ptr<const ConfigurationSchema>{};

                ConfigurationSettingDefinition autoSave;
                autoSave.key = "editor.auto_save";
                autoSave.type = ConfigurationValueType::Boolean;
                autoSave.defaultValue = "false";
                if (!registerSetting(std::move(autoSave))) return std::shared_ptr<const ConfigurationSchema>{};

                ConfigurationSettingDefinition autoSaveInterval;
                autoSaveInterval.key = "editor.auto_save_interval_seconds";
                autoSaveInterval.type = ConfigurationValueType::Integer;
                autoSaveInterval.defaultValue = "120";
                autoSaveInterval.minimum = 5;
                autoSaveInterval.maximum = 3600;
                if (!registerSetting(std::move(autoSaveInterval))) return std::shared_ptr<const ConfigurationSchema>{};

                ConfigurationSettingDefinition workers;
                workers.key = "jobs.worker_count";
                workers.type = ConfigurationValueType::Integer;
                workers.defaultValue = "0";
                workers.minimum = 0;
                workers.maximum = 256;
                if (!registerSetting(std::move(workers))) return std::shared_ptr<const ConfigurationSchema>{};

                ConfigurationSettingDefinition arena;
                arena.key = "memory.frame_arena_bytes";
                arena.type = ConfigurationValueType::Integer;
                arena.defaultValue = "1048576";
                arena.minimum = 65536;
                arena.maximum = 67108864;
                if (!registerSetting(std::move(arena))) return std::shared_ptr<const ConfigurationSchema>{};

                return std::shared_ptr<const ConfigurationSchema>(std::move(result));
            }();
            return schema;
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
        const auto schema = ProfileSchema();
        if (!schema || !candidate.AttachSchema(schema, true, issues))
            return false;

        // Clear only profile-owned keys back to schema defaults before applying
        // the next profile. Unrelated project/user keys remain untouched.
        std::unordered_map<std::string, std::string> profileDefaults;
        for (const auto& [key, definition] : schema->Definitions())
            profileDefaults.emplace(key, definition.defaultValue);
        if (!candidate.SetMany(profileDefaults, issues))
            return false;

        const auto path = profilesDirectory / (std::string(Name(profile)) + ".cfg");
        if (!candidate.Load(path, issues))
            return false;
        if (candidate.Get("runtime.profile") != Name(profile))
        {
            if (issues)
                issues->push_back({"runtime.profile",
                    "Profile file identity does not match the requested profile.",
                    candidate.Get("runtime.profile"), "profile.identity_mismatch"});
            return false;
        }
        configuration = std::move(candidate);
        return true;
    }
}
