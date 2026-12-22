#pragma once

#include "GPlatform/Renderer/InstancedDrawBuilder.hpp"

#include <GLES3/gl3.h>

#include <functional>
#include <span>

namespace GPlatform::Renderer
{
    // GLES 3.0 instance-stream executor. bindGroup must bind the group's
    // program, VAO, mesh vertex/index streams and material. Matrix attributes
    // occupy four consecutive locations beginning at firstMatrixAttribute.
    class GLESInstancedDrawExecutor final
    {
    public:
        using BindGroup = std::function<bool(const InstancedDrawGroup&)>;

        [[nodiscard]] static bool CreateInstanceBuffer(
            std::span<const InstanceTransform> instances,
            GLuint* output) noexcept;
        [[nodiscard]] static bool UpdateInstanceBuffer(
            std::span<const InstanceTransform> instances,
            GLuint instanceBuffer) noexcept;
        [[nodiscard]] static bool Draw(
            const InstancedDrawBatch& batch,
            GLuint instanceBuffer,
            const BindGroup& bindGroup,
            GLuint firstMatrixAttribute = 4) noexcept;
    };
}
