#include "GPlatform/Renderer/D3D12Backend.hpp"
#include <dxgi1_6.h>
#include <chrono>
#include <cstring>
#include <limits>
namespace GPlatform::Renderer {
bool D3D12Backend::Initialize() noexcept {
 if(m_initialized) return CheckRenderThread();
 Microsoft::WRL::ComPtr<IDXGIFactory4> factory;
 if(FAILED(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)))) return false;
 HRESULT result=E_FAIL;
 if(!m_forceWarp) result=D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&m_device));
 if(FAILED(result)) {
  Microsoft::WRL::ComPtr<IDXGIAdapter> warp;
  if(FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) ||
     FAILED(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&m_device)))) return false;
 }
 D3D12_COMMAND_QUEUE_DESC q{}; q.Type=D3D12_COMMAND_LIST_TYPE_DIRECT; q.Priority=D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
 if(FAILED(m_device->CreateCommandQueue(&q,IID_PPV_ARGS(&m_queue))) ||
    FAILED(m_device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&m_fence)))) { Shutdown(); return false; }
 m_fenceEvent=CreateEventW(nullptr,FALSE,FALSE,nullptr);
 if(!m_fenceEvent) { Shutdown(); return false; }
 m_renderThread=std::this_thread::get_id(); m_initialized=true; ++m_generation; return true;
}
bool D3D12Backend::CreateBuffer(const BackendBufferDesc& d,const void* initialData,BackendResourceHandle* output) noexcept {
 if(!IsReady() || !CheckRenderThread() || !output || d.size==0) return false;
 D3D12_HEAP_PROPERTIES heap{}; heap.Type=D3D12_HEAP_TYPE_UPLOAD; heap.CreationNodeMask=1; heap.VisibleNodeMask=1;
 D3D12_RESOURCE_DESC desc{}; desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER; desc.Width=static_cast<UINT64>(d.size);
 desc.Height=1; desc.DepthOrArraySize=1; desc.MipLevels=1; desc.Format=DXGI_FORMAT_UNKNOWN;
 desc.SampleDesc.Count=1; desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
 BufferRecord record;
 if(FAILED(m_device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&record.resource)))) return false;
 D3D12_RANGE readRange{0,0}; if(FAILED(record.resource->Map(0,&readRange,&record.mapped))) return false;
 if(initialData) std::memcpy(record.mapped,initialData,d.size);
 if(m_nextResourceId==0) { ReleaseBuffer(record); return false; }
 const auto id=m_nextResourceId++;
 try { auto inserted=m_buffers.try_emplace(id); if(!inserted.second) { ReleaseBuffer(record); return false; } inserted.first->second=std::move(record); }
 catch(...) { ReleaseBuffer(record); return false; }
 *output={id,m_generation}; return true;
}
void* D3D12Backend::NativeResource(BackendResourceHandle h) const noexcept { return GetBuffer(h); }
bool D3D12Backend::RetireResource(BackendResourceHandle h) noexcept {
 if(!IsReady() || !CheckRenderThread() || !h || h.generation!=m_generation) return false;
 auto it=m_buffers.find(h.id); if(it==m_buffers.end() || it->second.retired) return false;
 auto& record=it->second; record.retireFenceValue=m_lastSignaledValue;
 if(record.retireFenceValue==0 || m_fence->GetCompletedValue()>=record.retireFenceValue) { ReleaseBuffer(record); m_buffers.erase(it); return true; }
 record.retired=true; return true;
}
bool D3D12Backend::Submit() noexcept {
 if(!IsReady() || !CheckRenderThread() || !SignalFence()) return false;
 CollectRetired(); return true;
}
bool D3D12Backend::Execute(ID3D12CommandList* const* lists,UINT count) noexcept {
 if(!IsReady() || !CheckRenderThread() || (count && !lists)) return false;
 if(count) m_queue->ExecuteCommandLists(count,lists);
 return Submit();
}
bool D3D12Backend::SignalFence() noexcept {
 const auto value=m_nextFenceValue++; if(FAILED(m_queue->Signal(m_fence.Get(),value))) return false;
 m_lastSignaledValue=value; return true;
}
bool D3D12Backend::WaitForFence(std::uint64_t value,std::uint32_t timeout) noexcept {
 const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(timeout);
 while(m_fence->GetCompletedValue()<value) {
  if(FAILED(m_fence->SetEventOnCompletion(value,m_fenceEvent))) return false;
  const auto now=std::chrono::steady_clock::now();
  if(now>=deadline) return false;
  const auto remaining=std::chrono::duration_cast<std::chrono::milliseconds>(deadline-now).count();
  const DWORD wait=static_cast<DWORD>((remaining>static_cast<long long>((std::numeric_limits<DWORD>::max)()))?(std::numeric_limits<DWORD>::max)():remaining);
  if(WaitForSingleObject(m_fenceEvent,wait)!=WAIT_OBJECT_0) return false;
 }
 return true;
}
bool D3D12Backend::WaitIdle(std::uint32_t timeout) noexcept {
 if(!IsReady() || !CheckRenderThread() || !SignalFence()) return false;
 const bool done=WaitForFence(m_lastSignaledValue,timeout); if(done) CollectRetired(); return done;
}
void D3D12Backend::CollectRetired() noexcept {
 const auto completed=m_fence?m_fence->GetCompletedValue():0;
 for(auto it=m_buffers.begin();it!=m_buffers.end();) {
  auto& r=it->second;
  if(r.retired && r.retireFenceValue<=completed) { ReleaseBuffer(r); it=m_buffers.erase(it); } else ++it;
 }
}
void D3D12Backend::ReleaseBuffer(BufferRecord& b) noexcept {
 if(b.resource && b.mapped) b.resource->Unmap(0,nullptr);
 b.mapped=nullptr; b.resource.Reset();
}
void D3D12Backend::Shutdown() noexcept {
 if(m_initialized && CheckRenderThread()) (void)WaitIdle(5000);
 for(auto& e:m_buffers) ReleaseBuffer(e.second);
 m_buffers.clear(); m_queue.Reset(); m_fence.Reset(); m_device.Reset();
 if(m_fenceEvent) { CloseHandle(m_fenceEvent); m_fenceEvent=nullptr; }
 m_initialized=false; m_renderThread={}; m_lastSignaledValue=0; m_nextFenceValue=1;
}
bool D3D12Backend::CheckRenderThread() const noexcept { return m_renderThread==std::this_thread::get_id(); }
bool D3D12Backend::IsReady() const noexcept { return m_initialized && m_device && m_queue && m_fence && m_fenceEvent; }
void* D3D12Backend::MappedData(BackendResourceHandle h) const noexcept {
 if(!IsReady() || !CheckRenderThread() || h.generation!=m_generation) return nullptr;
 const auto it=m_buffers.find(h.id); return it==m_buffers.end() || it->second.retired?nullptr:it->second.mapped;
}
ID3D12Resource* D3D12Backend::GetBuffer(BackendResourceHandle h) const noexcept {
 if(!IsReady() || !CheckRenderThread() || h.generation!=m_generation) return nullptr;
 const auto it=m_buffers.find(h.id); return it==m_buffers.end() || it->second.retired?nullptr:it->second.resource.Get();
}
}
