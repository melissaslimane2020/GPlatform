#pragma once

#include "GPlatform/Scene/Scene.hpp"

#include <array>

namespace GPlatform::Renderer
{
    // Backend-neutral scene submission data. Matrices use DirectX-compatible
    // row-major storage so callers can populate them without including a graphics API.
    struct SceneRenderRequest
    {
        const Scene::Scene* scene = nullptr;
        std::array<float, 16> viewMatrix{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        std::array<float, 16> projectionMatrix{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        bool editorModelingActive = false;
        float fallbackRotation = 0.0f;
    };

    // Stable scene-rendering contract shared by renderer backends.
    // Device creation, GPU resources and backend-specific asset uploads are not
    // part of this interface.
    class SceneRenderer
    {
    public:
        virtual ~SceneRenderer() = default;

        [[nodiscard]] virtual bool Initialize() noexcept = 0;
        [[nodiscard]] virtual bool IsInitialized() const noexcept = 0;
        virtual void Render(const SceneRenderRequest& request) noexcept = 0;
        virtual void Shutdown() noexcept = 0;
    };
}
