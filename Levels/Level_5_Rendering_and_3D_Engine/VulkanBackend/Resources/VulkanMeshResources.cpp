#include "VulkanMeshResources.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <limits>
#include <utility>

namespace GPlatform::Renderer::Android::Detail {
namespace {
constexpr VkDeviceSize kMaximumMeshUploadBytes = 256ull * 1024ull * 1024ull;
constexpr const char* kNoDevice = "Vulkan mesh resources require an initialized Vulkan device.";
constexpr const char* kInvalidMesh = "Mesh data, counts, stride, or index format are invalid.";
constexpr const char* kAllocationFailed = "Vulkan mesh buffer or memory allocation failed.";
constexpr const char* kUploadFailed = "Vulkan staging upload or queue submission failed.";
}

VulkanMeshResources::VulkanMeshResources(VkPhysicalDevice physical, VkDevice device, VkQueue queue,
                                         std::uint32_t queueFamily, std::mutex& queueMutex) noexcept
    : m_physical(physical), m_device(device), m_queue(queue), m_queueMutex(queueMutex) {
    if (physical == VK_NULL_HANDLE || device == VK_NULL_HANDLE || queue == VK_NULL_HANDLE) return;
    VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    poolInfo.queueFamilyIndex = queueFamily;
    poolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT | VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    if (vkCreateCommandPool(device, &poolInfo, nullptr, &m_commandPool) != VK_SUCCESS) return;

    VkCommandBufferAllocateInfo commandInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    commandInfo.commandPool = m_commandPool;
    commandInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    commandInfo.commandBufferCount = 1;
    if (vkAllocateCommandBuffers(device, &commandInfo, &m_commandBuffer) != VK_SUCCESS) {
        Shutdown();
        return;
    }
    VkFenceCreateInfo fenceInfo{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    if (vkCreateFence(device, &fenceInfo, nullptr, &m_uploadFence) != VK_SUCCESS) {
        Shutdown();
        return;
    }
    m_ready = true;
}

VulkanMeshResources::~VulkanMeshResources() { Shutdown(); }

bool VulkanMeshResources::FindMemoryType(std::uint32_t bits, VkMemoryPropertyFlags required,
                                         VkMemoryPropertyFlags preferred, std::uint32_t& type,
                                         VkMemoryPropertyFlags& actual) const noexcept {
    VkPhysicalDeviceMemoryProperties properties{};
    vkGetPhysicalDeviceMemoryProperties(m_physical, &properties);
    int bestScore = -1;
    for (std::uint32_t i = 0; i < properties.memoryTypeCount; ++i) {
        if ((bits & (1u << i)) == 0) continue;
        const auto flags = properties.memoryTypes[i].propertyFlags;
        if ((flags & required) != required) continue;
        const auto score = static_cast<int>(__builtin_popcount(flags & preferred));
        if (score > bestScore) {
            bestScore = score;
            type = i;
            actual = flags;
        }
    }
    return bestScore >= 0;
}

bool VulkanMeshResources::CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                                       VkMemoryPropertyFlags required,
                                       VkMemoryPropertyFlags preferred,
                                       BufferAllocation& output) noexcept {
    if (size == 0 || m_device == VK_NULL_HANDLE) return false;
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size = size;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(m_device, &info, nullptr, &output.buffer) != VK_SUCCESS) return false;

    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(m_device, output.buffer, &requirements);
    std::uint32_t memoryType = 0;
    VkMemoryPropertyFlags actual = 0;
    if (!FindMemoryType(requirements.memoryTypeBits, required, preferred, memoryType, actual)) {
        DestroyBuffer(output);
        return false;
    }
    VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    allocation.allocationSize = requirements.size;
    allocation.memoryTypeIndex = memoryType;
    if (vkAllocateMemory(m_device, &allocation, nullptr, &output.memory) != VK_SUCCESS) {
        DestroyBuffer(output);
        return false;
    }
    if (vkBindBufferMemory(m_device, output.buffer, output.memory, 0) != VK_SUCCESS) {
        DestroyBuffer(output);
        return false;
    }
    output.allocationSize = requirements.size;
    output.memoryProperties = actual;
    return true;
}

void VulkanMeshResources::DestroyBuffer(BufferAllocation& allocation) noexcept {
    if (m_device != VK_NULL_HANDLE && allocation.buffer != VK_NULL_HANDLE)
        vkDestroyBuffer(m_device, allocation.buffer, nullptr);
    if (m_device != VK_NULL_HANDLE && allocation.memory != VK_NULL_HANDLE)
        vkFreeMemory(m_device, allocation.memory, nullptr);
    allocation = {};
}

bool VulkanMeshResources::Upload(const void* vertexData, VkDeviceSize vertexBytes,
                                 const void* indexData, VkDeviceSize indexBytes,
                                 Mesh& output) noexcept {
    const VkDeviceSize indexOffset = (vertexBytes + 3u) & ~VkDeviceSize{3u};
    if (indexOffset < vertexBytes || indexBytes > std::numeric_limits<VkDeviceSize>::max() - indexOffset)
        return false;
    const VkDeviceSize stagingBytes = indexOffset + indexBytes;
    BufferAllocation staging;
    if (!CreateBuffer(stagingBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                      VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, staging)) return false;

    void* mapped = nullptr;
    if (vkMapMemory(m_device, staging.memory, 0, staging.allocationSize, 0, &mapped) != VK_SUCCESS) {
        DestroyBuffer(staging);
        return false;
    }
    std::memcpy(mapped, vertexData, static_cast<std::size_t>(vertexBytes));
    std::memcpy(static_cast<std::byte*>(mapped) + static_cast<std::size_t>(indexOffset), indexData, static_cast<std::size_t>(indexBytes));
    if ((staging.memoryProperties & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) == 0) {
        VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};
        range.memory = staging.memory;
        range.offset = 0;
        range.size = VK_WHOLE_SIZE;
        if (vkFlushMappedMemoryRanges(m_device, 1, &range) != VK_SUCCESS) {
            vkUnmapMemory(m_device, staging.memory);
            DestroyBuffer(staging);
            return false;
        }
    }
    vkUnmapMemory(m_device, staging.memory);

    const auto destinationMemory = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    if (!CreateBuffer(vertexBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                      destinationMemory, destinationMemory, output.vertex) ||
        !CreateBuffer(indexBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                      destinationMemory, destinationMemory, output.index)) {
        DestroyBuffer(staging);
        DestroyBuffer(output.vertex);
        DestroyBuffer(output.index);
        return false;
    }

    if (vkWaitForFences(m_device, 1, &m_uploadFence, VK_TRUE, UINT64_MAX) != VK_SUCCESS ||
        vkResetCommandBuffer(m_commandBuffer, 0) != VK_SUCCESS) {
        DestroyBuffer(staging);
        DestroyBuffer(output.vertex);
        DestroyBuffer(output.index);
        return false;
    }
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (vkBeginCommandBuffer(m_commandBuffer, &begin) != VK_SUCCESS) {
        DestroyBuffer(staging);
        DestroyBuffer(output.vertex);
        DestroyBuffer(output.index);
        return false;
    }
    VkBufferCopy vertexCopy{0, 0, vertexBytes};
    VkBufferCopy indexCopy{indexOffset, 0, indexBytes};
    vkCmdCopyBuffer(m_commandBuffer, staging.buffer, output.vertex.buffer, 1, &vertexCopy);
    vkCmdCopyBuffer(m_commandBuffer, staging.buffer, output.index.buffer, 1, &indexCopy);
    std::array<VkBufferMemoryBarrier, 2> barriers{};
    for (auto& barrier : barriers) {
        barrier.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.offset = 0;
        barrier.size = VK_WHOLE_SIZE;
    }
    barriers[0].buffer = output.vertex.buffer;
    barriers[0].dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;
    barriers[1].buffer = output.index.buffer;
    barriers[1].dstAccessMask = VK_ACCESS_INDEX_READ_BIT;
    vkCmdPipelineBarrier(m_commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, 0, 0, nullptr,
                         static_cast<std::uint32_t>(barriers.size()), barriers.data(), 0, nullptr);
    if (vkEndCommandBuffer(m_commandBuffer) != VK_SUCCESS) {
        DestroyBuffer(staging);
        DestroyBuffer(output.vertex);
        DestroyBuffer(output.index);
        return false;
    }
    if (vkResetFences(m_device, 1, &m_uploadFence) != VK_SUCCESS) {
        DestroyBuffer(staging);
        DestroyBuffer(output.vertex);
        DestroyBuffer(output.index);
        return false;
    }
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &m_commandBuffer;
    VkResult submitted;
    {
        std::lock_guard<std::mutex> queueLock(m_queueMutex);
        submitted = vkQueueSubmit(m_queue, 1, &submit, m_uploadFence);
    }
    if (submitted != VK_SUCCESS) {
        // A failed submit leaves the reset fence unsignaled. Recreate it in the
        // signaled state so a later upload cannot wait forever on an unused fence.
        vkDestroyFence(m_device, m_uploadFence, nullptr);
        m_uploadFence = VK_NULL_HANDLE;
        VkFenceCreateInfo recoveryFence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        recoveryFence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        if (vkCreateFence(m_device, &recoveryFence, nullptr, &m_uploadFence) != VK_SUCCESS)
            m_ready = false;
        DestroyBuffer(staging);
        DestroyBuffer(output.vertex);
        DestroyBuffer(output.index);
        return false;
    }
    if (vkWaitForFences(m_device, 1, &m_uploadFence, VK_TRUE, UINT64_MAX) != VK_SUCCESS) {
        m_ready = false; // Device loss or an unrecoverable synchronization failure.
        DestroyBuffer(staging);
        DestroyBuffer(output.vertex);
        DestroyBuffer(output.index);
        return false;
    }
    DestroyBuffer(staging);
    return true;
}

bool VulkanMeshResources::Create(const void* vertices, std::size_t vertexBytes,
                                 std::uint32_t vertexCount, std::uint32_t vertexStride,
                                 const void* indices, std::size_t indexBytes,
                                 std::uint32_t indexCount, std::uint32_t indexElementSize,
                                 std::uint64_t* handle, const char** error) noexcept {
    if (handle) *handle = 0;
    if (error) *error = kInvalidMesh;
    if (!m_ready || !handle) {
        if (error) *error = kNoDevice;
        return false;
    }
    if (!vertices || !indices || vertexCount == 0 || indexCount == 0 || vertexStride == 0 ||
        (indexElementSize != 2 && indexElementSize != 4) ||
        vertexCount > std::numeric_limits<std::size_t>::max() / vertexStride ||
        indexCount > std::numeric_limits<std::size_t>::max() / indexElementSize ||
        vertexBytes == 0 || indexBytes == 0 ||
        vertexBytes != static_cast<std::size_t>(vertexCount) * vertexStride ||
        indexBytes != static_cast<std::size_t>(indexCount) * indexElementSize ||
        vertexBytes > kMaximumMeshUploadBytes || indexBytes > kMaximumMeshUploadBytes ||
        vertexBytes > std::numeric_limits<VkDeviceSize>::max() - indexBytes) return false;

    // Reject out-of-range indices before any GPU allocation or command recording.
    const auto* indexData = static_cast<const std::byte*>(indices);
    for (std::uint32_t i = 0; i < indexCount; ++i) {
        std::uint32_t index = 0;
        if (indexElementSize == 2) {
            std::uint16_t value = 0;
            std::memcpy(&value, indexData + static_cast<std::size_t>(i) * 2u, sizeof(value));
            index = value;
        } else {
            std::memcpy(&index, indexData + static_cast<std::size_t>(i) * 4u, sizeof(index));
        }
        if (index >= vertexCount) return false;
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_nextHandle == 0 || m_nextHandle == std::numeric_limits<std::uint64_t>::max()) {
        if (error) *error = "Vulkan mesh handle space is exhausted.";
        return false;
    }
    Mesh mesh{};
    if (!Upload(vertices, static_cast<VkDeviceSize>(vertexBytes), indices,
                static_cast<VkDeviceSize>(indexBytes), mesh)) {
        if (error) *error = kUploadFailed;
        return false;
    }
    mesh.indexCount = indexCount;
    mesh.indexType = indexElementSize == 2 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32;
    const auto id = m_nextHandle++;
    try {
        m_meshes.emplace(id, mesh);
    } catch (...) {
        DestroyBuffer(mesh.vertex);
        DestroyBuffer(mesh.index);
        if (error) *error = kAllocationFailed;
        return false;
    }
    *handle = id;
    if (error) *error = "";
    return true;
}

void VulkanMeshResources::Destroy(std::uint64_t handle) noexcept {
    if (handle == 0) return;
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto found = m_meshes.find(handle);
    if (found == m_meshes.end()) return;
    {
        std::lock_guard<std::mutex> queueLock(m_queueMutex);
        if (vkDeviceWaitIdle(m_device) != VK_SUCCESS) return;
    }
    DestroyBuffer(found->second.vertex);
    DestroyBuffer(found->second.index);
    m_meshes.erase(found);
}

bool VulkanMeshResources::CreateInstanceBuffer(const void* data, std::size_t byteCount,
                                                std::uint64_t* handle, const char** error) noexcept {
    if (handle) *handle = 0;
    if (error) *error = kInvalidMesh;
    if (!m_ready || !handle) {
        if (error) *error = kNoDevice;
        return false;
    }
    if (!data || byteCount == 0 || byteCount > kMaximumMeshUploadBytes ||
        byteCount > std::numeric_limits<VkDeviceSize>::max()) return false;

    std::lock_guard<std::mutex> lock(m_mutex);
    BufferAllocation allocation;
    if (!CreateBuffer(static_cast<VkDeviceSize>(byteCount), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, allocation)) {
        if (error) *error = kAllocationFailed;
        return false;
    }

    void* mapped = nullptr;
    if (vkMapMemory(m_device, allocation.memory, 0, allocation.allocationSize, 0, &mapped) != VK_SUCCESS) {
        DestroyBuffer(allocation);
        if (error) *error = kAllocationFailed;
        return false;
    }
    std::memcpy(mapped, data, byteCount);
    if ((allocation.memoryProperties & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) == 0) {
        VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};
        range.memory = allocation.memory;
        range.offset = 0;
        range.size = VK_WHOLE_SIZE;
        const VkResult flushed = vkFlushMappedMemoryRanges(m_device, 1, &range);
        vkUnmapMemory(m_device, allocation.memory);
        if (flushed != VK_SUCCESS) {
            DestroyBuffer(allocation);
            if (error) *error = kAllocationFailed;
            return false;
        }
    } else {
        vkUnmapMemory(m_device, allocation.memory);
    }

    if (m_nextHandle == 0) {
        DestroyBuffer(allocation);
        if (error) *error = kAllocationFailed;
        return false;
    }
    const std::uint64_t id = m_nextHandle++;
    try {
        if (!m_instanceBuffers.emplace(id, std::move(allocation)).second) {
            DestroyBuffer(allocation);
            if (error) *error = kAllocationFailed;
            return false;
        }
    } catch (...) {
        DestroyBuffer(allocation);
        if (error) *error = kAllocationFailed;
        return false;
    }
    *handle = id;
    if (error) *error = "";
    return true;
}

void VulkanMeshResources::DestroyInstanceBuffer(std::uint64_t handle) noexcept {
    if (handle == 0) return;
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto found = m_instanceBuffers.find(handle);
    if (found == m_instanceBuffers.end()) return;
    {
        std::lock_guard<std::mutex> queueLock(m_queueMutex);
        if (vkDeviceWaitIdle(m_device) != VK_SUCCESS) return;
    }
    DestroyBuffer(found->second);
    m_instanceBuffers.erase(found);
}

bool VulkanMeshResources::RecordDraw(VkCommandBuffer commandBuffer, std::uint64_t handle,
                                     std::uint32_t instanceCount, const char** error) noexcept {
    if (error) *error = "Unknown Vulkan mesh handle or invalid command buffer.";
    if (!m_ready || commandBuffer == VK_NULL_HANDLE || instanceCount == 0) return false;
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto found = m_meshes.find(handle);
    if (found == m_meshes.end()) return false;
    const VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(commandBuffer, 0, 1, &found->second.vertex.buffer, &offset);
    vkCmdBindIndexBuffer(commandBuffer, found->second.index.buffer, 0, found->second.indexType);
    vkCmdDrawIndexed(commandBuffer, found->second.indexCount, instanceCount, 0, 0, 0);
    if (error) *error = "";
    return true;
}

bool VulkanMeshResources::RecordInstancedDraw(VkCommandBuffer commandBuffer,
    std::uint64_t meshHandle, std::uint64_t instanceBufferHandle,
    std::uint32_t firstIndex, std::uint32_t indexCount,
    std::uint32_t firstInstance, std::uint32_t instanceCount,
    const char** error) noexcept {
    if (error) *error = "Unknown mesh/instance buffer or invalid Vulkan draw range.";
    if (!m_ready || commandBuffer == VK_NULL_HANDLE || instanceCount == 0 || indexCount == 0)
        return false;
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto mesh = m_meshes.find(meshHandle);
    const auto instances = m_instanceBuffers.find(instanceBufferHandle);
    if (mesh == m_meshes.end() || instances == m_instanceBuffers.end() ||
        firstIndex > mesh->second.indexCount ||
        indexCount > mesh->second.indexCount - firstIndex ||
        firstInstance > std::numeric_limits<std::uint32_t>::max() - instanceCount)
        return false;

    const VkBuffer buffers[]{mesh->second.vertex.buffer, instances->second.buffer};
    const VkDeviceSize offsets[]{0, 0};
    vkCmdBindVertexBuffers(commandBuffer, 0, 2, buffers, offsets);
    vkCmdBindIndexBuffer(commandBuffer, mesh->second.index.buffer, 0, mesh->second.indexType);
    vkCmdDrawIndexed(commandBuffer, indexCount, instanceCount, firstIndex, 0, firstInstance);
    if (error) *error = "";
    return true;
}

void VulkanMeshResources::Shutdown() noexcept {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_device != VK_NULL_HANDLE) vkDeviceWaitIdle(m_device);
    for (auto& item : m_meshes) {
        DestroyBuffer(item.second.vertex);
        DestroyBuffer(item.second.index);
    }
    m_meshes.clear();
    for (auto& item : m_instanceBuffers)
        DestroyBuffer(item.second);
    m_instanceBuffers.clear();
    if (m_device != VK_NULL_HANDLE && m_uploadFence != VK_NULL_HANDLE)
        vkDestroyFence(m_device, m_uploadFence, nullptr);
    if (m_device != VK_NULL_HANDLE && m_commandPool != VK_NULL_HANDLE)
        vkDestroyCommandPool(m_device, m_commandPool, nullptr);
    m_uploadFence = VK_NULL_HANDLE;
    m_commandBuffer = VK_NULL_HANDLE;
    m_commandPool = VK_NULL_HANDLE;
    m_ready = false;
}
} // namespace GPlatform::Renderer::Android::Detail
