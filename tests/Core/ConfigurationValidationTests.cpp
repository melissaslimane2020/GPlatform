#include "GPlatform/Core/Configuration.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <utility>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{
    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }

    GPlatform::Core::ConfigurationSettingDefinition EnumSetting(
        std::string key, std::string defaultValue, std::vector<std::string> values)
    {
        GPlatform::Core::ConfigurationSettingDefinition definition;
        definition.key = std::move(key);
        definition.type = GPlatform::Core::ConfigurationValueType::Enumeration;
        definition.defaultValue = std::move(defaultValue);
        definition.allowedValues = std::move(values);
        return definition;
    }
}

int main()
{
    using namespace GPlatform::Core;
    try
    {
        auto schema = std::make_shared<ConfigurationSchema>();
        std::string error;

        ConfigurationSettingDefinition backend = EnumSetting(
            "renderer.backend", "d3d11", {"d3d11", "vulkan"});
        Require(schema->Register(backend, &error), "backend schema registration failed");

        ConfigurationSettingDefinition validationLayers = EnumSetting(
            "renderer.validation_layers", "off", {"on", "off"});
        Require(schema->Register(validationLayers, &error), "validation layers schema registration failed");

        ConfigurationSettingDefinition volume;
        volume.key = "audio.master_volume";
        volume.type = ConfigurationValueType::Number;
        volume.defaultValue = "0.8";
        volume.minimum = 0.0;
        volume.maximum = 1.0;
        Require(schema->Register(volume, &error), "volume schema registration failed");

        ConfigurationSettingDefinition workers;
        workers.key = "runtime.workers";
        workers.type = ConfigurationValueType::Integer;
        workers.defaultValue = "4";
        workers.minimum = 1;
        workers.maximum = 64;
        workers.required = true;
        Require(schema->Register(workers, &error), "workers schema registration failed");

        ConfigurationDependencyRule vulkanNeedsValidation;
        vulkanNeedsValidation.triggerKey = "renderer.backend";
        vulkanNeedsValidation.triggerValues = {"vulkan"};
        vulkanNeedsValidation.dependentKey = "renderer.validation_layers";
        vulkanNeedsValidation.allowedValues = {"on"};
        vulkanNeedsValidation.message = "Vulkan backend requires validation layers to be enabled.";
        Require(schema->AddDependency(vulkanNeedsValidation, &error), "dependency registration failed");

        ConfigurationDependencyRule d3d11ForbidsValidation;
        d3d11ForbidsValidation.triggerKey = "renderer.backend";
        d3d11ForbidsValidation.triggerValues = {"d3d11"};
        d3d11ForbidsValidation.dependentKey = "renderer.validation_layers";
        d3d11ForbidsValidation.forbiddenValues = {"on"};
        d3d11ForbidsValidation.message = "Validation layers are not supported by this D3D11 profile.";
        Require(schema->AddDependency(d3d11ForbidsValidation, &error), "conflict rule registration failed");

        Configuration settings;
        std::vector<ConfigurationValidationIssue> issues;
        Require(settings.AttachSchema(schema, true, &issues), "schema attach/defaults failed");
        Require(settings.Get("renderer.backend") == "d3d11", "default backend missing");

        // Individual updates cannot leave a cross-setting invariant broken.
        Require(!settings.Set("renderer.backend", "vulkan"), "dependency-invalid Set was accepted");
        Require(settings.Get("renderer.backend") == "d3d11", "failed Set mutated live configuration");

        // Related changes are validated and committed atomically.
        Require(settings.SetMany({
            {"renderer.backend", "vulkan"},
            {"renderer.validation_layers", "on"}
        }, &issues), "valid dependent update was rejected");
        Require(settings.Get("renderer.backend") == "vulkan", "atomic backend update not committed");

        Require(!settings.Set("renderer.validation_layers", "off"), "required dependent value was removed");
        Require(settings.Get("renderer.validation_layers") == "on", "rejected dependency update mutated state");

        Require(!settings.Set("audio.master_volume", "1.01"), "out-of-range number was accepted");
        Require(!settings.Set("audio.master_volume", "nan"), "non-finite number was accepted");
        Require(!settings.Set("runtime.workers", "2.5"), "fractional integer was accepted");
        Require(settings.Set("audio.master_volume", "0.35"), "valid number was rejected");

        // Diagnostics identify the setting, offending value, and machine-readable reason.
        auto invalidValues = std::unordered_map<std::string, std::string>{
            {"renderer.backend", "vulkan"},
            {"renderer.validation_layers", "off"},
            {"audio.master_volume", "4.0"},
            {"runtime.workers", "4"}
        };
        Require(!schema->Validate(invalidValues, issues), "invalid snapshot passed validation");
        bool sawRange = false;
        bool sawDependency = false;
        for (const auto& issue : issues)
        {
            if (issue.key == "audio.master_volume" && issue.value == "4.0" && issue.code == "value.invalid")
                sawRange = true;
            if (issue.key == "renderer.validation_layers" &&
                issue.code == "dependency.value_not_allowed" && !issue.message.empty())
                sawDependency = true;
        }
        Require(sawRange && sawDependency, "validation diagnostics are incomplete");

        // Load is transactional: malformed or dependency-invalid files never partially apply.
        const auto path = std::filesystem::temp_directory_path() / "gplatform-validation-engine-test.cfg";
        const auto oldVolume = settings.Get("audio.master_volume");
        {
            std::ofstream out(path, std::ios::trunc);
            out << "renderer.backend = vulkan\n";
            out << "renderer.validation_layers = off\n";
            out << "audio.master_volume = 0.2\n";
            out << "runtime.workers = 8\n";
        }
        Require(!settings.Load(path, &issues), "dependency-invalid file was loaded");
        Require(settings.Get("audio.master_volume") == oldVolume, "failed load partially mutated configuration");
        Require(!issues.empty(), "failed load did not return diagnostics");

        {
            std::ofstream out(path, std::ios::trunc);
            out << "renderer.backend = vulkan\n";
            out << "renderer.validation_layers = on\n";
            out << "audio.master_volume = 0.2\n";
            out << "runtime.workers = 8\n";
        }
        Require(settings.Load(path, &issues), "valid configuration file was rejected");
        Require(settings.GetInt("runtime.workers", 0) == 8, "loaded integer setting mismatch");
        Require(settings.Save(path, &issues), "valid configuration could not be saved");
        std::filesystem::remove(path);

        // Schema registration rejects impossible defaults and malformed dependency references.
        ConfigurationSettingDefinition badDefault;
        badDefault.key = "broken.range";
        badDefault.type = ConfigurationValueType::Integer;
        badDefault.defaultValue = "0";
        badDefault.minimum = 1;
        Require(!schema->Register(badDefault, &error), "invalid schema default was registered");

        ConfigurationDependencyRule unknownDependency;
        unknownDependency.triggerKey = "missing.trigger";
        unknownDependency.triggerValues = {"yes"};
        unknownDependency.dependentKey = "runtime.workers";
        Require(!schema->AddDependency(unknownDependency, &error), "unknown dependency key was registered");

        std::cout << "Configuration validation engine tests passed.\n";
        return 0;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "Configuration validation engine test failed: " << exception.what() << '\n';
        return 1;
    }
}
