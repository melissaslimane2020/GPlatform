#include "GPlatform/Renderer/D3D11GpuLifetime.hpp"

#include <chrono>
#include <utility>
#include <Windows.h>

namespace GPlatform::Renderer
{
    D3D11GpuLifetime::~D3D11GpuLifetime() { Shutdown(); }

    bool D3D11GpuLifetime::Initialize(ID3D11Device* device, ID3D11DeviceContext* context) noexcept
    {
        if (!device || !context || m_initialized) return false;
        D3D11_QUERY_DESC queryDescription{};
        queryDescription.Query = D3D11_QUERY_EVENT;
        if (FAILED(device->CreateQuery(&queryDescription, &m_completionQuery))) return false;
        m_device = device;
        m_context = context;
        m_renderThread = std::this_thread::get_id();
        m_initialized = true;
        return true;
    }

    bool D3D11GpuLifetime::Enqueue(Work work) noexcept
    {
        if (!work || !m_initialized) return false;
        try
        {
            std::lock_guard lock(m_mutex);
            if (!m_initialized) return false;
            m_work.push_back(std::move(work));
            return true;
        }
        catch (...) { return false; }
    }

    bool D3D11GpuLifetime::Retire(Microsoft::WRL::ComPtr<IUnknown> resource) noexcept
    {
        if (!resource || !m_initialized) return false;
        try
        {
            std::lock_guard lock(m_mutex);
            if (!m_initialized) return false;
            m_retire.push_back(std::move(resource));
            return true;
        }
        catch (...) { return false; }
    }

    bool D3D11GpuLifetime::Retire(std::shared_ptr<void> cpuResource) noexcept
    {
        if (!cpuResource || !m_initialized) return false;
        try
        {
            std::lock_guard lock(m_mutex);
            if (!m_initialized) return false;
            m_retireCpu.push_back(std::move(cpuResource));
            return true;
        }
        catch (...) { return false; }
    }

    bool D3D11GpuLifetime::CheckThread() const noexcept
    {
        std::lock_guard lock(m_mutex);
        return m_initialized && std::this_thread::get_id() == m_renderThread;
    }

    bool D3D11GpuLifetime::Process() noexcept
    {
        if (!CheckThread() || !PollCompleted()) return false;
        // Keep at most one submitted batch outstanding so the preallocated event
        // query can be safely reused only after GetData reports completion.
        {
            std::lock_guard lock(m_mutex);
            if (!m_inFlight.empty()) return true;
        }

        InFlightBatch batch;
        std::deque<Work> work;
        {
            std::lock_guard lock(m_mutex);
            if (m_work.empty() && m_retire.empty() && m_retireCpu.empty()) return true;
            work.swap(m_work);
            batch.retained.swap(m_retire);
            batch.retainedCpu.swap(m_retireCpu);
        }

        bool workFailed = false;
        for (auto& command : work)
        {
            try { command(m_device.Get(), m_context.Get()); }
            catch (...) { workFailed = true; }
        }

        m_context->End(m_completionQuery.Get());
        try
        {
            std::lock_guard lock(m_mutex);
            m_inFlight.push_back(std::move(batch));
        }
        catch (...)
        {
            // Keep all CPU/GPU references alive until the event query completes.
            while (m_context->GetData(m_completionQuery.Get(), nullptr, 0, 0) == S_FALSE)
                Sleep(1);
            return false;
        }
        return PollCompleted() && !workFailed;
    }

    bool D3D11GpuLifetime::PollCompleted() noexcept
    {
        std::lock_guard lock(m_mutex);
        if (m_inFlight.empty()) return true;
        const HRESULT result = m_context->GetData(m_completionQuery.Get(), nullptr, 0, 0);
        if (result == S_FALSE) return true;
        if (FAILED(result)) return false;
        m_inFlight.pop_front();
        return true;
    }

    bool D3D11GpuLifetime::WaitIdle(const std::uint32_t timeoutMilliseconds) noexcept
    {
        if (!CheckThread()) return false;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMilliseconds);
        bool idleFenceSubmitted = false;
        do
        {
            if (!Process()) return false;

            if (!idleFenceSubmitted)
            {
                std::lock_guard lock(m_mutex);
                if (m_work.empty() && m_retire.empty() && m_retireCpu.empty() && m_inFlight.empty())
                {
                    // Fence even an otherwise empty queue: callers use WaitIdle before
                    // resize/shutdown to cover direct-context draws submitted outside
                    // the queue as well.
                    m_context->End(m_completionQuery.Get());
                    try
                    {
                        m_inFlight.emplace_back();
                        idleFenceSubmitted = true;
                    }
                    catch (...)
                    {
                        while (m_context->GetData(m_completionQuery.Get(), nullptr, 0, 0) == S_FALSE)
                            Sleep(1);
                        idleFenceSubmitted = true;
                    }
                }
            }

            if (idleFenceSubmitted && PendingWorkCount() == 0 &&
                InFlightBatchCount() == 0 && RetainedResourceCount() == 0)
                return true;
            Sleep(1);
        } while (std::chrono::steady_clock::now() < deadline);
        return false;
    }

    void D3D11GpuLifetime::AbandonDevice() noexcept
    {
        std::lock_guard lock(m_mutex);
        m_work.clear();
        m_retire.clear();
        m_retireCpu.clear();
        m_inFlight.clear();
        m_completionQuery.Reset();
        m_context.Reset();
        m_device.Reset();
        m_initialized = false;
        m_renderThread = {};
    }

    void D3D11GpuLifetime::Shutdown() noexcept
    {
        if (m_initialized && CheckThread())
        {
            // A healthy device must retire every submitted batch before CPU-side
            // payloads and COM references are released. Device removal is the
            // only condition that permits abandoning outstanding GPU work.
            while (!WaitIdle(2000))
            {
                if (!m_device || FAILED(m_device->GetDeviceRemovedReason())) break;
            }
        }
        AbandonDevice();
    }

    std::size_t D3D11GpuLifetime::PendingWorkCount() const noexcept
    {
        std::lock_guard lock(m_mutex);
        return m_work.size();
    }

    std::size_t D3D11GpuLifetime::InFlightBatchCount() const noexcept
    {
        std::lock_guard lock(m_mutex);
        return m_inFlight.size();
    }

    std::size_t D3D11GpuLifetime::RetainedResourceCount() const noexcept
    {
        std::lock_guard lock(m_mutex);
        std::size_t count = m_retireCpu.size() + m_retire.size();
        for (const auto& batch : m_inFlight)
            count += batch.retained.size() + batch.retainedCpu.size();
        return count;
    }

    bool D3D11GpuLifetime::IsRenderThread() const noexcept { return CheckThread(); }
}
