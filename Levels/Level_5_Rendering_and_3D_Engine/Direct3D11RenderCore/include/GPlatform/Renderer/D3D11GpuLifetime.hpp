#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <cstddef>
#include <atomic>
#include <deque>
#include <functional>
#include <mutex>
#include <memory>
#include <thread>
#include <vector>

namespace GPlatform::Renderer
{
    // Render-thread-owned D3D11 submission and retirement queue.
    // Enqueued work is executed in FIFO order. Retired COM objects are kept alive
    // until an event query placed after the last submitted commands reports completion.
    // One batch is in flight at a time; this deliberately favors lifetime correctness over queue depth.
    class D3D11GpuLifetime final
    {
    public:
        using Work = std::function<void(ID3D11Device*, ID3D11DeviceContext*)>;

        D3D11GpuLifetime() = default;
        ~D3D11GpuLifetime();
        D3D11GpuLifetime(const D3D11GpuLifetime&) = delete;
        D3D11GpuLifetime& operator=(const D3D11GpuLifetime&) = delete;

        [[nodiscard]] bool Initialize(ID3D11Device* device, ID3D11DeviceContext* context) noexcept;
        // Enqueue/Retire are multi-producer safe. Process, WaitIdle, Shutdown and
        // AbandonDevice must be called by the device's render thread.
        [[nodiscard]] bool Enqueue(Work work) noexcept;
        [[nodiscard]] bool Retire(Microsoft::WRL::ComPtr<IUnknown> resource) noexcept;
        [[nodiscard]] bool Retire(std::shared_ptr<void> cpuResource) noexcept;
        [[nodiscard]] bool Process() noexcept;
        [[nodiscard]] bool WaitIdle(std::uint32_t timeoutMilliseconds) noexcept;
        void AbandonDevice() noexcept;
        void Shutdown() noexcept;

        [[nodiscard]] std::size_t PendingWorkCount() const noexcept;
        [[nodiscard]] std::size_t InFlightBatchCount() const noexcept;
        [[nodiscard]] std::size_t RetainedResourceCount() const noexcept;
        [[nodiscard]] bool IsRenderThread() const noexcept;

    private:
        struct InFlightBatch
        {
            std::vector<Microsoft::WRL::ComPtr<IUnknown>> retained;
            std::vector<std::shared_ptr<void>> retainedCpu;
        };

        [[nodiscard]] bool CheckThread() const noexcept;
        [[nodiscard]] bool PollCompleted() noexcept;

        Microsoft::WRL::ComPtr<ID3D11Device> m_device;
        Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_context;
        Microsoft::WRL::ComPtr<ID3D11Query> m_completionQuery;
        std::thread::id m_renderThread{};
        mutable std::mutex m_mutex;
        std::deque<Work> m_work;
        std::vector<Microsoft::WRL::ComPtr<IUnknown>> m_retire;
        std::vector<std::shared_ptr<void>> m_retireCpu;
        std::deque<InFlightBatch> m_inFlight;
        std::atomic_bool m_initialized{false};
    };
}
