#include "GPlatform/Renderer/InstancedDrawBuilder.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

int main()
{
    using namespace GPlatform::Renderer;

    RenderItemBatch source;
    source.worldId = 71;
    source.frame = 19;
    source.journalCursor = 204;
    source.items.resize(5);
    for (std::size_t i = 0; i < source.items.size(); ++i)
        source.items[i].worldMatrix[12] = static_cast<float>(i + 1);

    const std::vector<InstancedDrawMetadata> metadata{
        {"pbr", "mesh-a", "mat-red", 0, 36},
        {"pbr", "mesh-b", "mat-blue", 0, 24},
        {"pbr", "mesh-a", "mat-red", 0, 36},
        {"shadow", "mesh-a", "mat-red", 0, 36},
        {"pbr", "mesh-b", "mat-blue", 0, 24}
    };

    const auto built = InstancedDrawBuilder::Build(source, metadata);
    if (built.worldId != 71 || built.frame != 19 || built.journalCursor != 204)
        return 1;
    if (built.instanceBuffer.size() != source.items.size() ||
        built.sourceItemIndices.size() != source.items.size() || built.groups.size() != 3)
        return 2;

    // Groups are deterministic and material-homogeneous. The two mesh-b
    // instances and the two mesh-a/red instances each collapse into one draw.
    const auto& meshA = built.groups[0];
    const auto& meshB = built.groups[1];
    const auto& shadow = built.groups[2];
    if (meshA.pipelineKey != "pbr" || meshA.meshKey != "mesh-a" ||
        meshA.materialKey != "mat-red" || meshA.instanceCount != 2 ||
        meshA.firstInstance != 0)
        return 3;
    if (meshB.meshKey != "mesh-b" || meshB.materialKey != "mat-blue" ||
        meshB.instanceCount != 2 || meshB.firstInstance != 2)
        return 4;
    if (shadow.pipelineKey != "shadow" || shadow.instanceCount != 1 ||
        shadow.firstInstance != 4)
        return 5;

    // Instance records are tightly packed and retain their original transforms.
    if (built.instanceBuffer[0].worldMatrix[12] != 1.0f ||
        built.instanceBuffer[1].worldMatrix[12] != 3.0f ||
        built.instanceBuffer[2].worldMatrix[12] != 2.0f ||
        built.instanceBuffer[3].worldMatrix[12] != 5.0f ||
        built.instanceBuffer[4].worldMatrix[12] != 4.0f)
        return 6;
    if (built.sourceItemIndices != std::vector<std::size_t>{0, 2, 1, 4, 3})
        return 7;

    // The same mesh and pipeline must split into separate draws when
    // material bindings differ; material state is never shared accidentally.
    RenderItemBatch materialSplit;
    materialSplit.items.resize(2);
    const std::vector<InstancedDrawMetadata> differentMaterials{
        {"pbr", "shared-mesh", "red", 0, 12},
        {"pbr", "shared-mesh", "blue", 0, 12}
    };
    const auto splitResult = InstancedDrawBuilder::Build(materialSplit, differentMaterials);
    if (splitResult.groups.size() != 2 ||
        splitResult.groups[0].materialKey == splitResult.groups[1].materialKey ||
        splitResult.groups[0].instanceCount != 1 ||
        splitResult.groups[1].instanceCount != 1)
        return 13;

    RenderItemBatch empty;
    const std::vector<InstancedDrawMetadata> noMetadata;
    const auto emptyResult = InstancedDrawBuilder::Build(empty, noMetadata);
    if (!emptyResult.groups.empty() || !emptyResult.instanceBuffer.empty())
        return 8;

    auto expectInvalid = [](const RenderItemBatch& batch,
        const std::vector<InstancedDrawMetadata>& values) {
        try { (void)InstancedDrawBuilder::Build(batch, values); }
        catch (const std::invalid_argument&) { return true; }
        catch (const std::length_error&) { return true; }
        return false;
    };

    if (!expectInvalid(source, std::vector<InstancedDrawMetadata>(metadata.begin(), metadata.end() - 1)))
        return 9;
    auto invalid = metadata;
    invalid[0].materialKey.clear();
    if (!expectInvalid(source, invalid)) return 10;
    invalid = metadata;
    invalid[0].indexCount = 0;
    if (!expectInvalid(source, invalid)) return 11;
    invalid = metadata;
    source.items[0].worldMatrix[0] = std::numeric_limits<float>::quiet_NaN();
    if (!expectInvalid(source, invalid)) return 12;

    std::cout << "Instanced draw builder tests passed.\n";
    return 0;
}
