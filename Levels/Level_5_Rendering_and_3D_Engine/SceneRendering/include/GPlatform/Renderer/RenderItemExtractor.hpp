#pragma once

#include "GPlatform/Renderer/RenderItem.hpp"

namespace GPlatform::Renderer
{
    // Converts an immutable Level 3 snapshot into renderer-neutral value data.
    // Extraction performs no World queries, asset loading, device calls or
    // resource ownership changes.
    class RenderItemExtractor final
    {
    public:
        [[nodiscard]] static RenderItemBatch Extract(
            const Scene::RenderSnapshot& snapshot);
    };
}
