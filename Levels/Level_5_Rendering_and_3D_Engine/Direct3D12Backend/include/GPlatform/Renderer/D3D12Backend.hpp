#pragma once

#include "GPlatform/Renderer/IRenderBackend.hpp"

#include <Windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <deque>
#include <thread>
#include <unordered_map>

namespace GPlatform::Renderer
{
    // A real D3D12 device/graphics-queue backend. Upload buffers are persistently
    // mapped; retirement is deferred until the queue fence reaches their last
    // submitted-use value. The D3D12 device/queue are owned by this object.
    class D3D12Backend final : public IRenderBackend
    {
    public:
        explicit D3D12Backend(bool forceWarp = false) noexcept : m_forceWarp(forceWarp) {}
        ~D3D12Backend() override { Shutdown(); }

        [[nodiscard]] bool Initialize() noexcept override;
        [[nodiscard]] bool CreateBuffer(const BackendBufferDesc& description,
            const void* initialData, BackendResourceHandle* output) noexcept override;
        [[nodiscard]] bool RetireResource(BackendResourceHandle handle) noexcept override;
        [[nodiscard]] bool Submit() noexcept override;
        [[nodiscard]] bool WaitIdle(std::uint32_t timeoutMilliseconds) noexcept override;
        void Shutdown() noexcept override;
        [[nodiscard]] bool IsReady() const noexcept override;
        [[nodiscard]] RenderBackendApi Api() const noexcept override { return RenderBackendApi::Direct3D12; }
        [[nodiscard]] std::uint64_t DeviceGeneration() const noexcept override { return m_generation; }

        // Executes command lists on the owned direct queue and signals the fence
        // immediately after them. Callers must not submit directly to Queue().
        [[nodiscard]] bool Execute(ID3D12CommandList* const* commandLists, UINT count) noexcept;
        [[nodiscard]] ID3D12Device* Device() const noexcept { return m_device.Get(); }
        [[nodiscard]] ID3D12CommandQueue* Queue() const noexcept { return m_queue.Get(); }
        [[nodiscard]] ID3D12Resource* GetBuffer(BackendResourceHandle handle) const noexcept;
        [[nodiscard]] std::uint64_t LastSubmittedFenceValue() const noexcept { return m_lastSignaledValue; }

    private:
        struct BufferRecord
        {
            Microsoft::WRL::ComPtr<ID3D12Resource> resource;
            void* mapped = nullptr;
        };
        struct RetiredBuffer
        {
            std::uint64_t fenceValue = 0;
            BufferRecord buffer;
        };

        [[nodiscard]] bool CheckRenderThread() const noexcept;
        [[nodiscard]] bool SignalFence() noexcept;
        [[nodiscard]] bool WaitForFence(std::uint64_t value, std::uint32_t timeoutMilliseconds) noexcept;
        void CollectRetired() noexcept;
        static void ReleaseBuffer(BufferRecord& buffer) noexcept;

        bool m_forceWarp = false;
        bool m_initialized = false;
        std::thread::id m_renderThread{};
        Microsoft::WRL::ComPtr<ID3D12Device> m_device;
        Microsoft::WRL::ComPtr<ID3D12CommandQueue> m_queue;
        Microsoft::WRL::ComPtr<ID3D12Fence> m_fence;
        HANDLE m_fenceEvent = nullptr;
        std::uint64_t m_nextFenceValue = 1;
        std::uint64_t m_lastSignaledValue = 0;
        std::uint64_t m_generation = 0;
        std::uint64_t m_nextResourceId = 1;
        std::unordered_map<std::uint64_t, BufferRecord> m_buffers;
        std::deque<RetiredBuffer> m_retired;
    };
}
