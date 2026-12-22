#include "GPlatform/Renderer/LODSelector.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace GPlatform::Renderer
{
    namespace
    {
        bool IsFinite(const float value) noexcept
        {
            return std::isfinite(value);
        }

        bool IsValidInstance(const LODInstance& instance) noexcept
        {
            if (instance.levels.empty() || !IsFinite(instance.cameraDistance) ||
                instance.cameraDistance < 0.0f)
                return false;

            std::uint64_t previousTriangles = (std::numeric_limits<std::uint64_t>::max)();
            float previousError = -1.0f;
            for (const LODLevel& level : instance.levels)
            {
                if (level.meshAssetGuid.empty() || !IsFinite(level.geometricError) ||
                    level.geometricError < 0.0f || level.geometricError < previousError ||
                    level.triangleCount > previousTriangles)
                    return false;
                previousError = level.geometricError;
                previousTriangles = level.triangleCount;
            }

            return instance.previousLevel >= -1 &&
                (instance.previousLevel < 0 ||
                    static_cast<std::size_t>(instance.previousLevel) < instance.levels.size());
        }

        float ProjectedError(const LODLevel& level, const LODInstance& instance,
            const LODCamera& camera) noexcept
        {
            const float distance = (std::max)(instance.cameraDistance, camera.nearPlane);
            const float projectionScale = static_cast<float>(camera.viewportHeightPixels) /
                (2.0f * std::tan(camera.verticalFovRadians * 0.5f));
            return level.geometricError * projectionScale / distance;
        }

        std::uint64_t AddSaturated(const std::uint64_t left,
            const std::uint64_t right) noexcept
        {
            if (right > (std::numeric_limits<std::uint64_t>::max)() - left)
                return (std::numeric_limits<std::uint64_t>::max)();
            return left + right;
        }
    }

    LODSelectionResult LODSelector::Select(const std::vector<LODInstance>& instances,
        const LODCamera& camera, const LODPerformanceBudget& budget)
    {
        LODSelectionResult result;
        const float pi = 3.14159265358979323846f;
        if (!IsFinite(camera.verticalFovRadians) ||
            camera.verticalFovRadians <= 0.0f || camera.verticalFovRadians >= pi ||
            camera.viewportHeightPixels == 0 || !IsFinite(camera.nearPlane) ||
            camera.nearPlane <= 0.0f ||
            !IsFinite(budget.targetScreenSpaceErrorPixels) ||
            budget.targetScreenSpaceErrorPixels <= 0.0f ||
            !IsFinite(budget.hysteresisFraction) ||
            budget.hysteresisFraction < 0.0f || budget.hysteresisFraction > 0.5f)
        {
            result.validInput = false;
            return result;
        }

        std::unordered_set<std::uint64_t> identifiers;
        identifiers.reserve(instances.size());
        for (const LODInstance& instance : instances)
        {
            if (!IsValidInstance(instance) || !identifiers.insert(instance.instanceId).second)
            {
                result.validInput = false;
                result.selections.clear();
                return result;
            }
        }

        result.selections.reserve(instances.size());
        const float hysteresisLimit = budget.targetScreenSpaceErrorPixels *
            (1.0f + budget.hysteresisFraction);

        for (const LODInstance& instance : instances)
        {
            const std::size_t coarsest = instance.levels.size() - 1;
            std::size_t selected = 0;
            for (std::size_t index = coarsest + 1; index-- > 0;)
            {
                if (ProjectedError(instance.levels[index], instance, camera) <=
                    budget.targetScreenSpaceErrorPixels)
                {
                    selected = index;
                    break;
                }
            }

            if (instance.previousLevel >= 0)
            {
                const auto previous = static_cast<std::size_t>(instance.previousLevel);
                if (ProjectedError(instance.levels[previous], instance, camera) <=
                    hysteresisLimit)
                    selected = previous;
            }

            const LODLevel& level = instance.levels[selected];
            result.selections.push_back({
                instance.instanceId,
                static_cast<std::uint32_t>(selected),
                level.meshAssetGuid,
                ProjectedError(level, instance, camera),
                level.triangleCount,
                instance.previousLevel < 0 ||
                    static_cast<std::size_t>(instance.previousLevel) != selected,
                false
            });
            result.totalTriangles = AddSaturated(result.totalTriangles, level.triangleCount);
        }

        // Enforce the frame budget by taking the least costly quality reductions first.
        while (result.totalTriangles > budget.maximumTriangles)
        {
            std::size_t bestIndex = result.selections.size();
            double bestCost = (std::numeric_limits<double>::infinity)();
            std::uint64_t bestSaving = 0;

            for (std::size_t index = 0; index < result.selections.size(); ++index)
            {
                const LODSelection& current = result.selections[index];
                const LODInstance& instance = instances[index];
                const std::size_t next = static_cast<std::size_t>(current.levelIndex) + 1;
                if (next >= instance.levels.size())
                    continue;

                const LODLevel& nextLevel = instance.levels[next];
                if (nextLevel.triangleCount >= current.triangleCount)
                    continue;

                const std::uint64_t saving = current.triangleCount - nextLevel.triangleCount;
                const float nextError = ProjectedError(nextLevel, instance, camera);
                const double addedError = static_cast<double>(nextError) -
                    static_cast<double>(current.projectedErrorPixels);
                const double cost = (std::max)(0.0, addedError) /
                    static_cast<double>(saving);

                if (cost < bestCost || (cost == bestCost && saving > bestSaving))
                {
                    bestCost = cost;
                    bestSaving = saving;
                    bestIndex = index;
                }
            }

            if (bestIndex == result.selections.size())
            {
                result.budgetExceeded = true;
                break;
            }

            LODSelection& selection = result.selections[bestIndex];
            const LODInstance& instance = instances[bestIndex];
            const std::size_t next = static_cast<std::size_t>(selection.levelIndex) + 1;
            const LODLevel& nextLevel = instance.levels[next];
            result.totalTriangles -= selection.triangleCount - nextLevel.triangleCount;
            selection.levelIndex = static_cast<std::uint32_t>(next);
            selection.meshAssetGuid = nextLevel.meshAssetGuid;
            selection.projectedErrorPixels = ProjectedError(nextLevel, instance, camera);
            selection.triangleCount = nextLevel.triangleCount;
            selection.changedFromPrevious = instance.previousLevel < 0 ||
                static_cast<std::size_t>(instance.previousLevel) != next;
            selection.downgradedForBudget = true;
        }

        return result;
    }
}
