#include "GPlatform/Renderer/GLESInstancedDrawExecutor.hpp"

#include <cstdint>
#include <limits>
#include <utility>

namespace GPlatform::Renderer
{
    namespace
    {
        [[nodiscard]] bool ValidInstanceCount(std::span<const InstanceTransform> instances) noexcept
        {
            return !instances.empty() &&
                instances.size() <= static_cast<std::size_t>(
                    std::numeric_limits<GLsizeiptr>::max() / sizeof(InstanceTransform));
        }

        void RestoreArrayBuffer(GLint previous) noexcept
        {
            glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(previous));
        }
    }

    bool GLESInstancedDrawExecutor::CreateInstanceBuffer(
        std::span<const InstanceTransform> instances,
        GLuint* output) noexcept
    {
        if (output) *output = 0;
        if (!output || !ValidInstanceCount(instances) || glGetString(GL_VERSION) == nullptr)
            return false;

        GLint previous = 0;
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &previous);
        GLuint buffer = 0;
        glGenBuffers(1, &buffer);
        if (buffer == 0)
            return false;

        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        glBufferData(GL_ARRAY_BUFFER,
            static_cast<GLsizeiptr>(instances.size_bytes()),
            instances.data(), GL_DYNAMIC_DRAW);
        const GLenum error = glGetError();
        RestoreArrayBuffer(previous);
        if (error != GL_NO_ERROR)
        {
            glDeleteBuffers(1, &buffer);
            return false;
        }

        *output = buffer;
        return true;
    }

    bool GLESInstancedDrawExecutor::UpdateInstanceBuffer(
        std::span<const InstanceTransform> instances,
        GLuint instanceBuffer) noexcept
    {
        if (!instanceBuffer || !ValidInstanceCount(instances) || glGetString(GL_VERSION) == nullptr)
            return false;

        GLint previous = 0;
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &previous);
        glBindBuffer(GL_ARRAY_BUFFER, instanceBuffer);
        glBufferData(GL_ARRAY_BUFFER,
            static_cast<GLsizeiptr>(instances.size_bytes()),
            instances.data(), GL_DYNAMIC_DRAW);
        const GLenum error = glGetError();
        RestoreArrayBuffer(previous);
        return error == GL_NO_ERROR;
    }

    bool GLESInstancedDrawExecutor::Draw(
        const InstancedDrawBatch& batch,
        GLuint instanceBuffer,
        const BindGroup& bindGroup,
        GLuint firstMatrixAttribute) noexcept
    {
        if (!instanceBuffer || !bindGroup || batch.instanceBuffer.empty() ||
            batch.groups.empty() || glGetString(GL_VERSION) == nullptr ||
            firstMatrixAttribute > static_cast<GLuint>(std::numeric_limits<GLint>::max() - 3) ||
            batch.instanceBuffer.size() > static_cast<std::size_t>(
                std::numeric_limits<GLsizeiptr>::max() / sizeof(InstanceTransform)))
            return false;

        GLint previousArrayBuffer = 0;
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &previousArrayBuffer);
        const GLsizei stride = static_cast<GLsizei>(sizeof(InstanceTransform));
        for (const InstancedDrawGroup& group : batch.groups)
        {
            if (group.indexCount == 0 || group.instanceCount == 0 ||
                group.indexCount > static_cast<std::uint32_t>(std::numeric_limits<GLsizei>::max()) ||
                group.instanceCount > static_cast<std::uint32_t>(std::numeric_limits<GLsizei>::max()) ||
                group.firstInstance > batch.instanceBuffer.size() ||
                group.instanceCount > batch.instanceBuffer.size() - group.firstInstance ||
                group.firstIndex > std::numeric_limits<std::uint32_t>::max() / sizeof(std::uint32_t))
            {
                RestoreArrayBuffer(previousArrayBuffer);
                return false;
            }

            try
            {
                if (!bindGroup(group))
                {
                    RestoreArrayBuffer(previousArrayBuffer);
                    return false;
                }
            }
            catch (...)
            {
                RestoreArrayBuffer(previousArrayBuffer);
                return false;
            }

            glBindBuffer(GL_ARRAY_BUFFER, instanceBuffer);
            const std::uintptr_t groupBase =
                static_cast<std::uintptr_t>(group.firstInstance) * sizeof(InstanceTransform);
            for (GLuint column = 0; column < 4; ++column)
            {
                const GLuint attribute = firstMatrixAttribute + column;
                const std::uintptr_t offset = groupBase + column * sizeof(float) * 4;
                glEnableVertexAttribArray(attribute);
                glVertexAttribPointer(attribute, 4, GL_FLOAT, GL_FALSE, stride,
                    reinterpret_cast<const void*>(offset));
                glVertexAttribDivisor(attribute, 1);
            }

            const std::uintptr_t indexOffset =
                static_cast<std::uintptr_t>(group.firstIndex) * sizeof(std::uint32_t);
            glDrawElementsInstanced(GL_TRIANGLES, static_cast<GLsizei>(group.indexCount),
                GL_UNSIGNED_INT, reinterpret_cast<const void*>(indexOffset),
                static_cast<GLsizei>(group.instanceCount));
            if (glGetError() != GL_NO_ERROR)
            {
                RestoreArrayBuffer(previousArrayBuffer);
                return false;
            }
        }

        RestoreArrayBuffer(previousArrayBuffer);
        return true;
    }
}
