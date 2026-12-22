#include "GPlatform/Renderer/LODSelector.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <vector>

namespace
{
    using namespace GPlatform::Renderer;

    LODInstance MakeInstance(const std::uint64_t id, const float distance,
        const std::int32_t previous = -1)
    {
        return {id, distance,
            {
                {"mesh.high", 0.0f, 100'000},
                {"mesh.medium", 0.25f, 20'000},
                {"mesh.low", 1.0f, 2'000}
            },
            previous};
    }
}

int main()
{
    const LODCamera camera{1.04719755f, 1080, 0.01f};
    LODPerformanceBudget budget{1.0f, 0.15f, 1'000'000};

    const auto nearObject = LODSelector::Select({MakeInstance(1, 2.0f)}, camera, budget);
    if (!nearObject.validInput || nearObject.selections.size() != 1 ||
        nearObject.selections[0].levelIndex != 0 ||
        nearObject.selections[0].meshAssetGuid != "mesh.high")
        return 1;

    const auto farObject = LODSelector::Select({MakeInstance(2, 2'000.0f)}, camera, budget);
    if (!farObject.validInput || farObject.selections[0].levelIndex != 2 ||
        farObject.selections[0].meshAssetGuid != "mesh.low")
        return 2;

    // A previous coarse level remains stable inside the hysteresis band.
    const auto hysteresis = LODSelector::Select({MakeInstance(3, 850.0f, 2)}, camera, budget);
    if (!hysteresis.validInput || hysteresis.selections[0].levelIndex != 2)
        return 3;

    // A hard triangle budget forces deterministic quality reductions.
    budget.maximumTriangles = 22'000;
    const auto constrained = LODSelector::Select(
        {MakeInstance(4, 2.0f), MakeInstance(5, 2.0f)}, camera, budget);
    if (!constrained.validInput || constrained.totalTriangles > budget.maximumTriangles ||
        constrained.selections.size() != 2 ||
        (!constrained.selections[0].downgradedForBudget &&
            !constrained.selections[1].downgradedForBudget))
        return 4;

    budget.maximumTriangles = 1;
    const auto exhausted = LODSelector::Select({MakeInstance(6, 2.0f)}, camera, budget);
    if (!exhausted.validInput || !exhausted.budgetExceeded ||
        exhausted.totalTriangles != 2'000)
        return 5;

    budget.maximumTriangles = 1'000'000;
    auto invalidCamera = camera;
    invalidCamera.verticalFovRadians = std::numeric_limits<float>::quiet_NaN();
    if (LODSelector::Select({MakeInstance(7, 10.0f)}, invalidCamera, budget).validInput)
        return 6;

    auto invalidChain = MakeInstance(8, 10.0f);
    invalidChain.levels[2].triangleCount = 30'000;
    if (LODSelector::Select({invalidChain}, camera, budget).validInput)
        return 7;

    if (LODSelector::Select({MakeInstance(9, 10.0f), MakeInstance(9, 20.0f)},
        camera, budget).validInput)
        return 8;

    std::cout << "LOD selector tests passed.\n";
    return 0;
}
