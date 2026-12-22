#pragma once
#include <vulkan/vulkan.h>
#include <cstdint>
#include <cstddef>
#include <mutex>
#include <unordered_map>

namespace GPlatform::Renderer::Android::Detail {
class VulkanMeshResources final {
public:
    VulkanMeshResources(VkPhysicalDevice physical, VkDevice device, VkQueue queue,
                        std::uint32_t queueFamily, std::mutex& queueMutex) noexcept;
    ~VulkanMeshResources();
    VulkanMeshResources(const VulkanMeshResources&) = delete;
    VulkanMeshResources& operator=(const VulkanMeshResources&) = delete;

    [[nodiscard]] bool IsReady() const noexcept { return m_ready; }
    [[nodiscard]] bool Create(const void* vertices, std::size_t vertexBytes,
                              std::uint32_t vertexCount, std::uint32_t vertexStride,
                              const void* indices, std::size_t indexBytes,
                              std::uint32_t indexCount, std::uint32_t indexElementSize,
                              std::uint64_t* handle, const char** error) noexcept;
    void Destroy(std::uint64_t handle) noexcept;
    [[nodiscard]] bool CreateInstanceBuffer(const void* data, std::size_t byteCount,
                                            std::uint64_t* handle, const char** error) noexcept;
    void DestroyInstanceBuffer(std::uint64_t handle) noexcept;
    [[nodiscard]] bool RecordDraw(VkCommandBuffer commandBuffer, std::uint64_t handle,
                                  std::uint32_t instanceCount, const char** error) noexcept;
    [[nodiscard]] bool RecordInstancedDraw(VkCommandBuffer commandBuffer,
        std::uint64_t meshHandle, std::uint64_t instanceBufferHandle,
        std::uint32_t firstIndex, std::uint32_t indexCount,
        std::uint32_t firstInstance, std::uint32_t instanceCount,
        const char** error) noexcept;
    void Shutdown() noexcept;

private:
    struct BufferAllocation {
        VkBuffer buffer{VK_NULL_HANDLE};
        VkDeviceMemory memory{VK_NULL_HANDLE};
        VkDeviceSize allocationSize{0};
        VkMemoryPropertyFlags memoryProperties{0};
    };
    struct Mesh {
        BufferAllocation vertex;
        BufferAllocation index;
        std::uint32_t indexCount{0};
        VkIndexType indexType{VK_INDEX_TYPE_UINT16};
    };

    [[nodiscard]] bool FindMemoryType(std::uint32_t bits, VkMemoryPropertyFlags required,
                                      VkMemoryPropertyFlags preferred, std::uint32_t& type,
                                      VkMemoryPropertyFlags& actual) const noexcept;
    [[nodiscard]] bool CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                                    VkMemoryPropertyFlags required,
                                    VkMemoryPropertyFlags preferred,
                                    BufferAllocation& output) noexcept;
    void DestroyBuffer(BufferAllocation& allocation) noexcept;
    [[nodiscard]] bool Upload(const void* vertexData, VkDeviceSize vertexBytes,
                              const void* indexData, VkDeviceSize indexBytes,
                              Mesh& output) noexcept;

    VkPhysicalDevice m_physical{VK_NULL_HANDLE};
    VkDevice m_device{VK_NULL_HANDLE};
    VkQueue m_queue{VK_NULL_HANDLE};
    VkCommandPool m_commandPool{VK_NULL_HANDLE};
    VkCommandBuffer m_commandBuffer{VK_NULL_HANDLE};
    VkFence m_uploadFence{VK_NULL_HANDLE};
    std::mutex& m_queueMutex;
    mutable std::mutex m_mutex;
    std::unordered_map<std::uint64_t, Mesh> m_meshes;
    std::unordered_map<std::uint64_t, BufferAllocation> m_instanceBuffers;
    std::uint64_t m_nextHandle{1};
    bool m_ready{false};
};
} // namespace GPlatform::Renderer::Android::Detail
