#pragma once

#include "GPlatform/Project/AssetImport/CIR.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace GPlatform::Project::LODCooking
{
    struct LODCookTier
    {
        // Switch to this tier when projected object coverage falls below this value.
        float screenCoverageThreshold = 0.5f;
        // Requested triangle count relative to the source mesh.
        float targetTriangleRatio = 0.5f;
    };

    struct LODCookOptions
    {
        std::vector<LODCookTier> tiers{{0.5f, 0.5f}, {0.25f, 0.25f}};
        std::uint32_t maxGridAttempts = 48;
    };

    struct LODBounds
    {
        std::array<float, 3> minimum{};
        std::array<float, 3> maximum{};
    };

    struct LODVertex
    {
        std::array<float, 3> position{};
        std::array<float, 3> normal{};
        std::array<float, 3> tangent{};
        std::array<float, 2> uv0{};
        std::array<std::uint32_t, 4> joints{};
        std::array<float, 4> weights{};
    };

    struct LODMorphTarget
    {
        std::string name;
        float initialWeight = 0.0f;
        std::vector<std::array<float, 3>> positionDeltas;
        std::vector<std::array<float, 3>> normalDeltas;
        std::vector<std::array<float, 3>> tangentDeltas;
    };

    struct LODMeshLevel
    {
        std::uint32_t level = 0;
        float screenCoverageThreshold = 1.0f;
        float targetTriangleRatio = 1.0f;
        float actualTriangleRatio = 1.0f;
        std::uint32_t sourceVertexCount = 0;
        std::uint32_t sourceTriangleCount = 0;
        std::vector<LODVertex> vertices;
        std::vector<std::uint32_t> indices;
        std::vector<LODMorphTarget> morphTargets;
        LODBounds bounds;
        // Error is the maximum/RMS source-vertex displacement to its cluster representative.
        // It is a measured vertex error, not a claimed Hausdorff surface bound.
        float maxVertexDisplacement = 0.0f;
        float rmsVertexDisplacement = 0.0f;
        float clusterCellSize = 0.0f;
    };

    struct LODArtifact
    {
        static constexpr std::uint32_t CurrentSchemaVersion = 1;
        std::uint32_t schemaVersion = CurrentSchemaVersion;
        std::string meshName;
        std::uint32_t materialIndex = 0;
        std::vector<LODMeshLevel> levels;
    };

    class LODCooker final
    {
    public:
        [[nodiscard]] static std::optional<LODArtifact> Cook(
            const AssetImport::CIRDocument& source, std::uint32_t meshIndex,
            const LODCookOptions& options = {}, std::string* error = nullptr);
        [[nodiscard]] static bool Validate(const LODArtifact& artifact,
            std::string* error = nullptr);
        [[nodiscard]] static std::optional<std::string> Serialize(
            const LODArtifact& artifact, std::string* error = nullptr);
        [[nodiscard]] static std::optional<LODArtifact> Deserialize(
            std::string_view json, std::string* error = nullptr);
    };
}
