#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Renderer
{
    using GpuResourceId = std::uint64_t;

    enum class ResourceClass : std::uint8_t
    {
        Texture, Mesh, GeometryBuffer, RenderTarget, Shader, Other, Count
    };

    enum class ResidencyState : std::uint8_t
    {
        Unloaded, Queued, Loading, Uploading, Resident, Evicting, Failed
    };

    struct ResourceUploadRequest
    {
        GpuResourceId id{};
        ResourceClass resourceClass{ResourceClass::Other};
        std::uint64_t generation{};
        std::shared_ptr<const std::vector<std::byte>> payload;
    };

    // Upload completion means the resource is usable by subsequent GPU work.
    // Eviction completion means its GPU allocation is no longer in use and released.
    class IResidencyBackend
    {
    public:
        using Completion = std::function<void(bool)>;
        virtual ~IResidencyBackend() = default;
        [[nodiscard]] virtual bool UploadAsync(ResourceUploadRequest request,
            Completion completion) noexcept = 0;
        [[nodiscard]] virtual bool EvictAsync(GpuResourceId id, std::uint64_t generation,
            std::uint64_t lastUseFence, Completion completion) noexcept = 0;
    };

    struct ResidencyResourceDesc
    {
        GpuResourceId id{};
        ResourceClass resourceClass{ResourceClass::Other};
        std::size_t gpuBytes{};
        std::int32_t priority{};
        bool pinned{};
        std::function<bool(std::vector<std::byte>&)> load;
    };

    struct ResidencySnapshot
    {
        GpuResourceId id{};
        ResourceClass resourceClass{ResourceClass::Other};
        ResidencyState state{ResidencyState::Unloaded};
        std::size_t gpuBytes{};
        std::int32_t priority{};
        std::uint64_t generation{};
        std::uint64_t lastUseFence{};
        std::uint32_t activeLeases{};
        std::string lastError;
    };

    class ResidencyLease final
    {
    public:
        ResidencyLease() = default;
        [[nodiscard]] explicit operator bool() const noexcept { return static_cast<bool>(m_token); }

    private:
        explicit ResidencyLease(std::shared_ptr<void> token) : m_token(std::move(token)) {}
        std::shared_ptr<void> m_token;
        friend class ResidencyManager;
    };

    class ResidencyManager final
    {
    public:
        static constexpr std::size_t ResourceClassCount = static_cast<std::size_t>(ResourceClass::Count);

        explicit ResidencyManager(IResidencyBackend& backend);
        ~ResidencyManager();
        ResidencyManager(const ResidencyManager&) = delete;
        ResidencyManager& operator=(const ResidencyManager&) = delete;

        [[nodiscard]] bool Register(ResidencyResourceDesc description);
        [[nodiscard]] bool RequestResident(GpuResourceId id, std::int32_t priorityBoost = 0);
        // Reload uses generations; active leases and GPU fences delay old-allocation retirement.
        [[nodiscard]] bool RequestReload(GpuResourceId id);
        [[nodiscard]] ResidencyLease Acquire(GpuResourceId id);
        [[nodiscard]] bool MarkUsed(GpuResourceId id, std::uint64_t submissionFence);
        void UpdateCompletedFence(std::uint64_t completedFence) noexcept;
        [[nodiscard]] bool SetBudget(ResourceClass resourceClass, std::size_t bytes) noexcept;
        [[nodiscard]] std::size_t Budget(ResourceClass resourceClass) const noexcept;
        [[nodiscard]] std::size_t ResidentBytes(ResourceClass resourceClass) const noexcept;
        [[nodiscard]] ResidencySnapshot Snapshot(GpuResourceId id) const;
        [[nodiscard]] std::vector<ResidencySnapshot> SnapshotAll() const;
        void Shutdown() noexcept;

    private:
        struct SharedState;
        std::shared_ptr<SharedState> m_state;
        class Worker;
        std::unique_ptr<Worker> m_worker;
    };
}
