#include "GPlatform/Renderer/D3D11BackendAdapter.hpp"
#include <limits>
#include <utility>
namespace GPlatform::Renderer {
bool D3D11BackendAdapter::Initialize() noexcept {
 if (!m_core.IsReady() || !m_core.GpuLifetime().IsRenderThread()) return false;
 m_initialized = true; return true;
}
bool D3D11BackendAdapter::CreateBuffer(const BackendBufferDesc& d,const void* initialData,BackendResourceHandle* output) noexcept {
 if (!IsReady() || !m_core.GpuLifetime().IsRenderThread() || !output || d.size==0 ||
     d.size>static_cast<std::size_t>((std::numeric_limits<UINT>::max)())) return false;
 D3D11_BUFFER_DESC desc{}; desc.ByteWidth=static_cast<UINT>(d.size);
 desc.Usage=D3D11_USAGE_DYNAMIC; desc.BindFlags=D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_INDEX_BUFFER; desc.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
 D3D11_SUBRESOURCE_DATA data{}; data.pSysMem=initialData;
 Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
 if (!m_core.CreateBuffer(desc,initialData?&data:nullptr,&buffer)) return false;
 const auto id=m_nextId++;
 try { m_buffers.emplace(id,std::move(buffer)); } catch (...) { return false; }
 *output={id,m_core.DeviceGeneration()}; return true;
}
void* D3D11BackendAdapter::NativeResource(BackendResourceHandle h) const noexcept {
 if (!IsReady() || !m_core.GpuLifetime().IsRenderThread() || h.generation!=m_core.DeviceGeneration()) return nullptr;
 const auto it=m_buffers.find(h.id); return it==m_buffers.end()?nullptr:it->second.Get();
}
bool D3D11BackendAdapter::RetireResource(BackendResourceHandle h) noexcept {
 if (!IsReady() || !m_core.GpuLifetime().IsRenderThread() || !h || h.generation!=m_core.DeviceGeneration()) return false;
 const auto it=m_buffers.find(h.id); if(it==m_buffers.end()) return false;
 Microsoft::WRL::ComPtr<IUnknown> retained;
 if(FAILED(it->second.As(&retained)) || !m_core.GpuLifetime().Retire(std::move(retained))) return false;
 m_buffers.erase(it); return true;
}
bool D3D11BackendAdapter::Submit() noexcept { return IsReady() && m_core.GpuLifetime().Process(); }
bool D3D11BackendAdapter::WaitIdle(std::uint32_t timeout) noexcept { return IsReady() && m_core.GpuLifetime().WaitIdle(timeout); }
void D3D11BackendAdapter::Shutdown() noexcept {
 if(!m_initialized || !m_core.GpuLifetime().IsRenderThread()) return;
 if(m_core.IsReady()) {
  for(auto& entry:m_buffers) { Microsoft::WRL::ComPtr<IUnknown> retained; if(SUCCEEDED(entry.second.As(&retained))) (void)m_core.GpuLifetime().Retire(std::move(retained)); }
  m_buffers.clear(); (void)m_core.GpuLifetime().WaitIdle(5000);
 } else m_buffers.clear();
 m_initialized=false;
}
bool D3D11BackendAdapter::IsReady() const noexcept { return m_initialized && m_core.IsReady(); }
}
