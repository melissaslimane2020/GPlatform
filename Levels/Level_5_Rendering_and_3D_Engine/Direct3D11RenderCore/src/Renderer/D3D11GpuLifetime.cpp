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

    bool D3D11GpuLifetime::CheckThread() const noexcept
    {
        return m_initialized && std::this_thread::get_id() == m_renderThread;
    }

    bool D3D11GpuLifetime::Process() noexcept
    {
        if (!CheckThread()) return false;
        if (!PollCompleted()) return false;

        std::deque<Work> work;
        std::vector<Microsoft::WRL::ComPtr<IUnknown>> retained;
        {
            std::lock_guard lock(m_mutex);
            work.swap(m_work);
            retained.swap(m_retire);
        }

        bool workFailed = false;
        for (auto& command : work)
        {
            try { command(m_device.Get(), m_context.Get()); }
            catch (...) { workFailed = true; }
        }

        if (!work.empty() || !retained.empty())
        {
            D3D11_QUERY_DESC description{};
            description.Query = D3D11_QUERY_EVENT;
            InFlightBatch batch;
            if (FAILED(m_device->CreateQuery(&description, &batch.completion)))
            {
                std::lock_guard lock(m_mutex);
                m_retire.insert(m_retire.end(),
                    std::make_move_iterator(retained.begin()), std::make_move_iterator(retained.end()));
                return false;
            }
            batch.retained = std::move(retained);
            m_context->End(batch.completion.Get());
            try { m_inFlight.push_back(std::move(batch)); }
            catch (...)
            {
                // Allocation failure must not release objects before the query completes.
                while (m_context->GetData(batch.completion.Get(), nullptr, 0, 0) == S_FALSE)
                    Sleep(1);
                return false;
            }
        }
        return PollCompleted() && !workFailed;
    }

    bool D3D11GpuLifetime::PollCompleted() noexcept
    {
        while (!m_inFlight.empty())
        {
            const HRESULT result = m_context->GetData(m_inFlight.front().completion.Get(), nullptr, 0, 0);
            if (result == S_FALSE) break;
            if (FAILED(result)) return false;
            m_inFlight.pop_front();
        }
        return true;
    }

    bool D3D11GpuLifetime::WaitIdle(const std::uint32_t timeoutMilliseconds) noexcept
    {
        if (!CheckThread()) return false;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMilliseconds);
        do
        {
            if (!Process()) return false;
            if (PendingWorkCount() == 0 && InFlightBatchCount() == 0 && RetainedResourceCount() == 0)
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
        m_inFlight.clear();
        m_context.Reset();
        m_device.Reset();
        m_initialized = false;
        m_renderThread = {};
    }

    void D3D11GpuLifetime::Shutdown() noexcept
    {
        if (m_initialized && CheckThread()) (void)WaitIdle(2000);
        AbandonDevice();
    }

    std::size_t D3D11GpuLifetime::PendingWorkCount() const noexcept
    {
        std::lock_guard lock(m_mutex);
        return m_work.size();
    }

    std::size_t D3D11GpuLifetime::InFlightBatchCount() const noexcept { return m_inFlight.size(); }

    std::size_t D3D11GpuLifetime::RetainedResourceCount() const noexcept
    {
        std::size_t count = 0;
        for (const auto& batch : m_inFlight) count += batch.retained.size();
        std::lock_guard lock(m_mutex);
        return count + m_retire.size();
    }

    bool D3D11GpuLifetime::IsRenderThread() const noexcept { return CheckThread(); }
}
