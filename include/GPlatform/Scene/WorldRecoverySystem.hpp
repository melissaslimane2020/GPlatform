#pragma once

#include "GPlatform/Scene/WorldPersistenceSystem.hpp"

#include <cmath>
#include <filesystem>
#include <set>
#include <string>
#include <unordered_set>
#include <vector>

namespace GPlatform::Scene
{
    enum class WorldValidationSeverity { Warning, Error };

    struct WorldValidationIssue
    {
        WorldValidationSeverity severity = WorldValidationSeverity::Error;
        std::string code;
        std::string message;
        EntityId entity = 0;
    };

    struct WorldValidationReport
    {
        std::vector<WorldValidationIssue> issues;
        std::size_t entitiesChecked = 0;
        std::size_t componentsChecked = 0;

        [[nodiscard]] bool IsValid() const noexcept
        {
            for (const auto& issue : issues)
                if (issue.severity == WorldValidationSeverity::Error) return false;
            return true;
        }

        [[nodiscard]] std::size_t ErrorCount() const noexcept
        {
            std::size_t count = 0;
            for (const auto& issue : issues)
                if (issue.severity == WorldValidationSeverity::Error) ++count;
            return count;
        }
    };

    struct WorldRecoveryResult
    {
        bool success = false;
        std::string error;
        std::filesystem::path checkpoint;
        WorldValidationReport validation;
        explicit operator bool() const noexcept { return success; }
    };

    // Validates live ECS invariants and performs staged, all-or-nothing recovery
    // from a durable WorldPersistenceSystem checkpoint. A failed recovery never
    // mutates the destination World.
    class WorldRecoverySystem final
    {
    public:
        [[nodiscard]] WorldValidationReport Validate(const World& world) const
        {
            WorldValidationReport report;
            report.entitiesChecked = world.EntityCount();

            std::unordered_set<EntityId> ids;
            ids.reserve(world.EntityCount());
            for (const Entity& entity : world.GetEntities())
            {
                if (entity.id == 0)
                    Add(report, "entity.zero_id", "Entity identifier must be non-zero.", entity.id);
                if (!ids.insert(entity.id).second)
                    Add(report, "entity.duplicate_id", "Duplicate entity identifier.", entity.id);
                if (entity.name.empty())
                    Add(report, "entity.empty_name", "Entity name cannot be empty.", entity.id);

                if (const auto* transform = world.GetComponent<TransformComponent>(entity.id))
                {
                    ++report.componentsChecked;
                    for (float value : transform->position)
                        if (!std::isfinite(value))
                            Add(report, "transform.non_finite_position", "Transform position contains NaN or infinity.", entity.id);
                    for (float value : transform->rotation)
                        if (!std::isfinite(value))
                            Add(report, "transform.non_finite_rotation", "Transform rotation contains NaN or infinity.", entity.id);
                    for (float value : transform->scale)
                        if (!std::isfinite(value) || std::abs(value) < 1.0e-7f)
                            Add(report, "transform.invalid_scale", "Transform scale must be finite and non-zero on every axis.", entity.id);
                }

                if (const auto* model = world.GetComponent<ModelComponent>(entity.id))
                {
                    ++report.componentsChecked;
                    if (model->assetGuid.empty())
                        Add(report, "asset.empty_model_guid", "Model component has an empty asset GUID.", entity.id);
                }
                if (const auto* material = world.GetComponent<MaterialComponent>(entity.id))
                {
                    ++report.componentsChecked;
                    if (material->assetGuid.empty())
                        Add(report, "asset.empty_material_guid", "Material component has an empty asset GUID.", entity.id);
                }
                if (const auto* texture = world.GetComponent<TextureComponent>(entity.id))
                {
                    ++report.componentsChecked;
                    if (texture->assetGuid.empty())
                        Add(report, "asset.empty_texture_guid", "Texture component has an empty asset GUID.", entity.id);
                }
                if (const auto* audio = world.GetComponent<AudioSourceComponent>(entity.id))
                {
                    ++report.componentsChecked;
                    std::unordered_set<std::string> sourceIds;
                    for (const auto& source : audio->sources)
                    {
                        if (source.sourceId.empty() || !sourceIds.insert(source.sourceId).second)
                            Add(report, "audio.invalid_source_id", "Audio source IDs must be non-empty and unique per entity.", entity.id);
                        if (source.assetGuid.empty())
                            Add(report, "audio.empty_asset_guid", "Audio source has an empty asset GUID.", entity.id);
                        if (!std::isfinite(source.volume) || source.volume < 0.0f ||
                            !std::isfinite(source.pitch) || source.pitch <= 0.0f ||
                            !std::isfinite(source.minDistance) || !std::isfinite(source.maxDistance) ||
                            source.minDistance < 0.0f || source.maxDistance <= source.minDistance)
                            Add(report, "audio.invalid_parameters", "Audio source volume, pitch, or distance range is invalid.", entity.id);
                    }
                }
                if (const auto* actor = world.GetComponent<ActorKindComponent>(entity.id))
                {
                    ++report.componentsChecked;
                    if (actor->kind != ActorKind::Character && actor->kind != ActorKind::Animal &&
                        actor->kind != ActorKind::Vehicle)
                        Add(report, "actor.invalid_kind", "Actor kind is outside the supported enum range.", entity.id);
                }
            }

            WorldHierarchyManager hierarchy(const_cast<World&>(world));
            const auto hierarchyReport = hierarchy.Validate();
            for (const auto& error : hierarchyReport.errors)
                Add(report, "hierarchy.inconsistent", error);
            return report;
        }

        // Parses and validates the complete snapshot without changing a live world.
        [[nodiscard]] WorldRecoveryResult ValidateCheckpoint(const std::filesystem::path& path) const
        {
            World staged;
            const auto loaded = m_persistence.Load(staged, path);
            if (!loaded)
                return Failure(path, loaded.error);
            WorldRecoveryResult result;
            result.checkpoint = path;
            result.validation = Validate(staged);
            result.success = result.validation.IsValid();
            if (!result.success) result.error = "Checkpoint parsed but failed world integrity validation.";
            return result;
        }

        // Creates a durable, atomically replaced checkpoint using the existing
        // versioned SceneSerializer path. Call before destructive world operations.
        [[nodiscard]] WorldRecoveryResult CreateCheckpoint(const World& world,
            const std::string& worldId, const std::wstring& worldName,
            const std::filesystem::path& path) const
        {
            WorldRecoveryResult result;
            result.checkpoint = path;
            result.validation = Validate(world);
            if (!result.validation.IsValid())
            {
                result.error = "Refusing to checkpoint an invalid world.";
                return result;
            }
            const auto saved = m_persistence.Save(world, worldId, worldName, path);
            result.success = saved.success;
            result.error = saved.error;
            return result;
        }

        // Loads into an isolated staging World, validates all invariants, and only
        // then replaces the destination. The destination's EventBus is retained.
        [[nodiscard]] WorldRecoveryResult Recover(World& destination,
            const std::filesystem::path& checkpoint) const
        {
            World staged;
            const auto loaded = m_persistence.Load(staged, checkpoint);
            if (!loaded)
                return Failure(checkpoint, loaded.error);

            WorldRecoveryResult result;
            result.checkpoint = checkpoint;
            result.validation = Validate(staged);
            if (!result.validation.IsValid())
            {
                result.error = "Recovery rejected: checkpoint contains invalid world state.";
                return result;
            }

            Core::EventBus* events = destination.GetEventBus();
            try
            {
                destination = std::move(staged);
                destination.SetEventBus(events);
            }
            catch (const std::exception& exception)
            {
                result.error = exception.what();
                return result;
            }
            result.success = true;
            return result;
        }

    private:
        mutable WorldPersistenceSystem m_persistence;

        static void Add(WorldValidationReport& report, std::string code,
            std::string message, EntityId entity = 0)
        {
            report.issues.push_back({WorldValidationSeverity::Error,
                std::move(code), std::move(message), entity});
        }

        static WorldRecoveryResult Failure(const std::filesystem::path& path, std::string error)
        {
            WorldRecoveryResult result;
            result.checkpoint = path;
            result.error = std::move(error);
            return result;
        }
    };
}
