#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace GPlatform::Renderer
{
    // LOD levels are ordered from finest (index 0) to coarsest (last index).
    // Geometric error is a conservative world-space deviation in the same
    // units as distance; triangle counts must be non-increasing.
    struct LODLevel final
    {
        std::string meshAssetGuid;
        float geometricError = 0.0f;
        std::uint64_t triangleCount = 0;
    };

    struct LODInstance final
    {
        // Stable per-instance key. It must be unique within one Select call.
        std::uint64_t instanceId = 0;
        float cameraDistance = 0.0f;
        std::vector<LODLevel> levels;
        // Previous frame's selected index, or -1 when no history is available.
        std::int32_t previousLevel = -1;
    };

    struct LODCamera final
    {
        float verticalFovRadians = 1.04719755f;
        std::uint32_t viewportHeightPixels = 1080;
        float nearPlane = 0.01f;
    };

    struct LODPerformanceBudget final
    {
        float targetScreenSpaceErrorPixels = 1.0f;
        float hysteresisFraction = 0.15f;
        std::uint64_t maximumTriangles = 2'000'000;
    };

    struct LODSelection final
    {
        std::uint64_t instanceId = 0;
        std::uint32_t levelIndex = 0;
        std::string meshAssetGuid;
        float projectedErrorPixels = 0.0f;
        std::uint64_t triangleCount = 0;
        bool changedFromPrevious = false;
        bool downgradedForBudget = false;
    };

    struct LODSelectionResult final
    {
        std::vector<LODSelection> selections;
        std::uint64_t totalTriangles = 0;
        bool validInput = true;
        bool budgetExceeded = false;
    };

    // CPU-side runtime LOD policy, independent of graphics API and GPU state.
    class LODSelector final
    {
    public:
        [[nodiscard]] static LODSelectionResult Select(
            const std::vector<LODInstance>& instances,
            const LODCamera& camera,
            const LODPerformanceBudget& budget);
    };
}
