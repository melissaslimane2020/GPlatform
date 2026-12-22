#include "GPlatform/Renderer/RenderQueueBuilder.hpp"

#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

int main()
{
    using namespace GPlatform::Renderer;

    RenderItemBatch batch;
    batch.items.resize(7);

    const std::vector<RenderQueueMetadata> metadata{
        {"z-pipeline", "mat-b", 3.0f, false},
        {"a-pipeline", "mat-z", 5.0f, false},
        {"a-pipeline", "mat-a", 9.0f, false},
        {"a-pipeline", "mat-a", 2.0f, false},
        {"pipeline-c", "mat-t", 2.0f, true},
        {"pipeline-b", "mat-u", 8.0f, true},
        {"pipeline-a", "mat-v", 8.0f, true}
    };

    const RenderQueue queue = RenderQueueBuilder::Build(batch, metadata);
    const std::vector<std::size_t> expectedOpaque{3, 2, 1, 0};
    const std::vector<std::size_t> expectedTransparent{5, 6, 4};

    if (queue.opaque != expectedOpaque || queue.transparent != expectedTransparent)
    {
        std::cerr << "Render queue sorting or stable transparency order failed.\n";
        return 1;
    }

    if (queue.opaque.size() + queue.transparent.size() != batch.items.size())
    {
        std::cerr << "Render queue lost or duplicated render items.\n";
        return 2;
    }

    bool rejectedCountMismatch = false;
    try
    {
        (void)RenderQueueBuilder::Build(batch,
            std::span<const RenderQueueMetadata>(metadata.data(), metadata.size() - 1));
    }
    catch (const std::invalid_argument&)
    {
        rejectedCountMismatch = true;
    }
    if (!rejectedCountMismatch) return 3;

    auto invalidDepth = metadata;
    invalidDepth[0].cameraDepth = std::numeric_limits<float>::quiet_NaN();
    bool rejectedNonFiniteDepth = false;
    try
    {
        (void)RenderQueueBuilder::Build(batch, invalidDepth);
    }
    catch (const std::invalid_argument&)
    {
        rejectedNonFiniteDepth = true;
    }
    if (!rejectedNonFiniteDepth) return 4;

    invalidDepth[0].cameraDepth = -1.0f;
    bool rejectedNegativeDepth = false;
    try
    {
        (void)RenderQueueBuilder::Build(batch, invalidDepth);
    }
    catch (const std::invalid_argument&)
    {
        rejectedNegativeDepth = true;
    }
    if (!rejectedNegativeDepth) return 5;

    RenderItemBatch emptyBatch;
    const std::vector<RenderQueueMetadata> emptyMetadata;
    const RenderQueue emptyQueue = RenderQueueBuilder::Build(emptyBatch, emptyMetadata);
    if (!emptyQueue.opaque.empty() || !emptyQueue.transparent.empty()) return 6;

    std::cout << "Render queue builder tests passed.\n";
    return 0;
}
