#include "GPlatform/Project/LODCooking/LODCooker.hpp"

#include <cassert>
#include <cmath>
#include <string>

using namespace GPlatform::Project::LODCooking;
using namespace GPlatform::Project::AssetImport;

int main()
{
    CIRDocument source;
    CIRMesh mesh;
    mesh.name = "GridSurface";
    mesh.materialIndex = 7;
    CIRBone boneA; boneA.name = "RootA";
    CIRBone boneB; boneB.name = "RootB";
    mesh.bones = {boneA, boneB};
    constexpr std::uint32_t side = 9;
    for (std::uint32_t y = 0; y < side; ++y)
        for (std::uint32_t x = 0; x < side; ++x)
        {
            CIRVertex vertex;
            vertex.position = {static_cast<float>(x), static_cast<float>(y), 0.0f};
            vertex.normal = {0.0f, 0.0f, 1.0f};
            vertex.tangent = {1.0f, 0.0f, 0.0f};
            vertex.uv0 = {static_cast<float>(x) / static_cast<float>(side - 1),
                          static_cast<float>(y) / static_cast<float>(side - 1)};
            vertex.joints = {0, 1, 0, 0};
            vertex.weights = (x % 2 == 0)
                ? std::array<float, 4>{1.0f, 0.0f, 0.0f, 0.0f}
                : std::array<float, 4>{0.0f, 1.0f, 0.0f, 0.0f};
            mesh.vertices.push_back(vertex);
        }
    for (std::uint32_t y = 0; y + 1 < side; ++y)
        for (std::uint32_t x = 0; x + 1 < side; ++x)
        {
            const auto a = y * side + x;
            const auto b = a + 1;
            const auto c = a + side;
            const auto d = c + 1;
            mesh.indices.insert(mesh.indices.end(), {a, b, d, a, d, c});
        }

    CIRMorphTarget morph;
    morph.name = "GentleWave";
    morph.initialWeight = 0.25f;
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i)
        morph.positionDeltas.push_back(CIRVec3{static_cast<float>(i) * 0.001f, 0.0f, 0.1f});
    mesh.morphTargets.push_back(morph);
    source.meshes.push_back(mesh);

    LODCookOptions options;
    options.tiers = {{0.5f, 0.5f}, {0.2f, 0.2f}};
    std::string error;
    const auto cooked = LODCooker::Cook(source, 0, options, &error);
    assert(cooked && error.empty());
    assert(cooked->schemaVersion == LODArtifact::CurrentSchemaVersion);
    assert(cooked->meshName == "GridSurface" && cooked->materialIndex == 7);
    assert(cooked->levels.size() == 3);

    const auto& sourceLevel = cooked->levels[0];
    const auto& medium = cooked->levels[1];
    const auto& low = cooked->levels[2];
    assert(sourceLevel.vertices.size() == mesh.vertices.size());
    assert(sourceLevel.indices == mesh.indices);
    assert(sourceLevel.screenCoverageThreshold == 1.0f);
    assert(medium.screenCoverageThreshold == 0.5f);
    assert(low.screenCoverageThreshold == 0.2f);
    assert(medium.indices.size() < sourceLevel.indices.size());
    assert(low.indices.size() < medium.indices.size());
    assert(medium.actualTriangleRatio <= medium.targetTriangleRatio);
    assert(low.actualTriangleRatio <= low.targetTriangleRatio);
    assert(medium.maxVertexDisplacement > 0.0f);
    assert(medium.rmsVertexDisplacement > 0.0f);
    assert(medium.bounds.minimum[0] <= medium.bounds.maximum[0]);
    assert(medium.morphTargets.size() == 1);
    assert(medium.morphTargets[0].positionDeltas.size() == medium.vertices.size());
    bool foundBlendedInfluences = false;
    for (const auto& vertex : medium.vertices)
    {
        double weightSum = 0.0;
        for (const auto weight : vertex.weights) weightSum += weight;
        if (weightSum > 0.0)
        {
            assert(std::abs(weightSum - 1.0) < 1.0e-5);
            if (vertex.weights[0] > 0.0f && vertex.weights[1] > 0.0f)
                foundBlendedInfluences = true;
        }
    }
    assert(foundBlendedInfluences);

    const auto encoded = LODCooker::Serialize(*cooked, &error);
    assert(encoded && error.empty());
    const auto decoded = LODCooker::Deserialize(*encoded, &error);
    assert(decoded && error.empty());
    assert(decoded->levels.size() == 3);
    assert(decoded->levels[1].indices == medium.indices);
    assert(decoded->levels[1].screenCoverageThreshold == medium.screenCoverageThreshold);
    assert(decoded->levels[1].bounds.minimum == medium.bounds.minimum);
    assert(std::abs(decoded->levels[1].maxVertexDisplacement -
                    medium.maxVertexDisplacement) < 1.0e-6f);
    assert(decoded->levels[2].morphTargets[0].positionDeltas.size() ==
           low.morphTargets[0].positionDeltas.size());

    auto invalid = *cooked;
    invalid.levels[1].screenCoverageThreshold = 0.9f;
    assert(!LODCooker::Validate(invalid, &error));
    invalid = *cooked;
    invalid.levels[1].indices[0] = 0xffffffffu;
    assert(!LODCooker::Validate(invalid, &error));
    invalid = *cooked;
    invalid.schemaVersion = 99;
    assert(!LODCooker::Validate(invalid, &error));
    invalid = *cooked;
    invalid.meshName.clear();
    assert(!LODCooker::Validate(invalid, &error));

    LODCookOptions badOptions;
    badOptions.tiers = {{0.25f, 0.5f}, {0.5f, 0.25f}};
    assert(!LODCooker::Cook(source, 0, badOptions, &error));
    assert(!LODCooker::Cook(source, 99, options, &error));
    assert(!LODCooker::Deserialize("{invalid json", &error));

    auto badSource = source;
    badSource.meshes[0].name.clear();
    assert(!LODCooker::Cook(badSource, 0, options, &error));
    badSource = source;
    badSource.meshes[0].indices[0] = 0xffffffffu;
    assert(!LODCooker::Cook(badSource, 0, options, &error));
    return 0;
}
