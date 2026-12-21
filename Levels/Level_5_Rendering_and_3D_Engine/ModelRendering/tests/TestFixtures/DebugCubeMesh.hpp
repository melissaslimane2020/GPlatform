#pragma once

#include "GPlatform/Project/AssetPipeline.hpp"

#include <memory>

namespace GPlatform::Renderer::TestFixtures
{
    // Explicit test-only geometry. Production renderers must receive meshes
    // through their asset registration APIs instead of manufacturing primitives.
    inline std::shared_ptr<const Project::MeshAsset> MakeDebugCubeMesh()
    {
        auto mesh = std::make_shared<Project::MeshAsset>();
        mesh->vertices = {
            {{-1.0f, -1.0f, -1.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f}},
            {{-1.0f,  1.0f, -1.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 0.0f}},
            {{ 1.0f,  1.0f, -1.0f}, {0.0f, 0.0f, -1.0f}, {1.0f, 0.0f}},
            {{ 1.0f, -1.0f, -1.0f}, {0.0f, 0.0f, -1.0f}, {1.0f, 1.0f}},
            {{-1.0f, -1.0f,  1.0f}, {0.0f, 0.0f,  1.0f}, {0.0f, 1.0f}},
            {{-1.0f,  1.0f,  1.0f}, {0.0f, 0.0f,  1.0f}, {0.0f, 0.0f}},
            {{ 1.0f,  1.0f,  1.0f}, {0.0f, 0.0f,  1.0f}, {1.0f, 0.0f}},
            {{ 1.0f, -1.0f,  1.0f}, {0.0f, 0.0f,  1.0f}, {1.0f, 1.0f}}
        };
        mesh->indices = {
            0, 1, 2, 0, 2, 3, 4, 6, 5, 4, 7, 6,
            4, 5, 1, 4, 1, 0, 3, 2, 6, 3, 6, 7,
            1, 5, 6, 1, 6, 2, 4, 0, 3, 4, 3, 7
        };
        return mesh;
    }
}
