#pragma once

#include "GPlatform/Scene/World.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace GPlatform::Transform
{
    class TransformSystem;
}

namespace GPlatform::Scene
{
    // Axis-aligned bounds supplied in mesh-local space and transformed into
    // world space when the snapshot is built. Invalid bounds are never published.
    struct RenderBounds
    {
        std::array<float, 3> minimum{};
        std::array<float, 3> maximum{};

        [[nodiscard]] bool IsValid() const noexcept;
    };

    struct RenderSnapshotItem
    {
        EntityHandle entity{};
        // Row-major 4x4 matrix, column-vector convention, matching TransformSystem.
        std::array<float, 16> worldMatrix{
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f
        };
        std::string meshAssetGuid;
        Project::AssetReference meshAssetReference;
        std::string materialAssetGuid;
        Project::AssetReference materialAssetReference;
        RenderBounds worldBounds{};
        bool hasWorldBounds = false;
    };

    // A value snapshot: all data and asset references are copied from World.
    // The only published form is shared_ptr<const RenderSnapshot>, so render
    // consumers cannot mutate a frame after it has been captured.
    class RenderSnapshot final
    {
    public:
        [[nodiscard]] std::uint64_t WorldId() const noexcept { return m_worldId; }
        [[nodiscard]] std::uint64_t Frame() const noexcept { return m_frame; }
        [[nodiscard]] std::uint64_t JournalCursor() const noexcept { return m_journalCursor; }
        [[nodiscard]] const std::vector<RenderSnapshotItem>& Items() const noexcept { return m_items; }
        [[nodiscard]] std::size_t Size() const noexcept { return m_items.size(); }
        [[nodiscard]] bool Empty() const noexcept { return m_items.empty(); }

    private:
        friend class RenderSnapshotBuilder;

        RenderSnapshot(std::uint64_t worldId, std::uint64_t frame,
            std::uint64_t journalCursor, std::vector<RenderSnapshotItem> items)
            : m_worldId(worldId),
              m_frame(frame),
              m_journalCursor(journalCursor),
              m_items(std::move(items))
        {
        }

        const std::uint64_t m_worldId;
        const std::uint64_t m_frame;
        const std::uint64_t m_journalCursor;
        const std::vector<RenderSnapshotItem> m_items;
    };

    class RenderSnapshotBuilder final
    {
    public:
        // The Level 5 asset system supplies local mesh bounds through this
        // callback. Keeping resolution outside Level 3 avoids taking ownership
        // of renderer resources or inventing bounds when an asset is unavailable.
        using BoundsProvider = std::function<std::optional<RenderBounds>(
            const ModelComponent&, const MaterialComponent*)>;

        [[nodiscard]] static std::shared_ptr<const RenderSnapshot> Build(
            World& world,
            const Transform::TransformSystem& transforms,
            std::uint64_t frame,
            BoundsProvider boundsProvider = {});
    };
}
