#include "GPlatform/Renderer/D3D11BackendAdapter.hpp"

#include <limits>
#include <utility>

namespace GPlatform::Renderer
{
    bool D3D11BackendAdapter::Initialize() noexcept
    {
        if (!m_core.IsReady())
            return false;
        m_initialized = true;
        return true;
    }

    bool D3D11BackendAdapter::CreateBuffer(const BackendBufferDesc& description,
        const void* initialData, BackendResourceHandle* output) noexcept
    {
        if (!IsReady() || output == nullptr || description.size == 0 ||
            description.size > static_cast<std::size_t>((std::numeric_limits<UINT>::max)()))
            return false;

        D3D11_BUFFER_DESC nativeDescription{};
        nativeDescription.ByteWidth = static_cast<UINT>(description.size);
        nativeDescription.Usage = D3D11_USAGE_DYNAMIC;
        nativeDescription.BindFlags = 0;
        nativeDescription.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

        D3D11_SUBRESOURCE_DATA data{};
        data.pSysMem = initialData;
        Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
        if (!m_core.CreateBuffer(nativeDescription, initialData ? &data : nullptr, &buffer))
            return false;

        const std::uint64_t id = m_nextId++;
        try
        {
            m_buffers.emplace(id, std::move(buffer));
        }
        catch (...)
        {
            return false;
        }
        *output = BackendResourceHandle{id, m_core.DeviceGeneration()};
        return true;
    }

    bool D3D11BackendAdapter::RetireResource(BackendResourceHandle handle) noexcept
    {
        if (!IsReady() || !handle || handle.generation != m_core.DeviceGeneration())
            return false;
        const auto found = m_buffers.find(handle.id);
        if (found == m_buffers.end())
            return false;

        Microsoft::WRL::ComPtr<IUnknown> retained;
        if (FAILED(found->second.As(&retained)) || !m_core.GpuLifetime().Retire(std::move(retained)))
            return false;
        m_buffers.erase(found);
        return true;
    }

    bool D3D11BackendAdapter::Submit() noexcept
    {
        return IsReady() && m_core.GpuLifetime().Process();
    }

    bool D3D11BackendAdapter::WaitIdle(std::uint32_t timeoutMilliseconds) noexcept
    {
        return IsReady() && m_core.GpuLifetime().WaitIdle(timeoutMilliseconds);
    }

    void D3D11BackendAdapter::Shutdown() noexcept
    {
        if (!m_initialized)
            return;
        if (m_core.IsReady())
        {
            for (auto& entry : m_buffers)
            {
                Microsoft::WRL::ComPtr<IUnknown> retained;
                if (SUCCEEDED(entry.second.As(&retained)))
                    (void)m_core.GpuLifetime().Retire(std::move(retained));
            }
            m_buffers.clear();
            (void)m_core.GpuLifetime().WaitIdle(5000);
        }
        else
        {
            m_buffers.clear();
        }
        m_initialized = false;
    }

    bool D3D11BackendAdapter::IsReady() const noexcept
    {
        return m_initialized && m_core.IsReady();
    }
}
