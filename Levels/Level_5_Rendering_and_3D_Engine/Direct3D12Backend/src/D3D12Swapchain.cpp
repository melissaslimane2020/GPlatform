#include "GPlatform/Renderer/D3D12Swapchain.hpp"
#include <limits>
#include <utility>
namespace GPlatform::Renderer {
namespace {
bool DeviceFailure(HRESULT h) noexcept {
 return h==DXGI_ERROR_DEVICE_REMOVED||h==DXGI_ERROR_DEVICE_RESET||
        h==DXGI_ERROR_DEVICE_HUNG||h==DXGI_ERROR_DRIVER_INTERNAL_ERROR;
}
}
bool D3D12Swapchain::Initialize(const D3D12SwapchainDesc& d) noexcept {
 if(!m_backend.IsReady()||!m_backend.IsRenderThread()||!d.window||
    d.bufferCount<2||d.bufferCount>4||d.colorFormat==DXGI_FORMAT_UNKNOWN||
    d.depthFormat==DXGI_FORMAT_UNKNOWN) return false;
 Shutdown(); m_desc=d; m_width=d.width?d.width:1U; m_height=d.height?d.height:1U;
 m_suspended=d.width==0||d.height==0;
 Microsoft::WRL::ComPtr<IDXGIFactory4> f;
 HRESULT hr=CreateDXGIFactory2(0,IID_PPV_ARGS(&f)); if(FAILED(hr)) return Fail(hr);
 Microsoft::WRL::ComPtr<IDXGIFactory5> f5;
 if(SUCCEEDED(f.As(&f5))){ BOOL supported=FALSE;
  if(SUCCEEDED(f5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING,&supported,sizeof(supported)))) m_tearing=supported==TRUE; }
 hr=m_backend.Device()->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&m_fence));
 if(FAILED(hr)) return Fail(hr);
 m_event=CreateEventW(nullptr,FALSE,FALSE,nullptr); if(!m_event){Shutdown();return false;}
 return CreateChainAndTargets();
}
bool D3D12Swapchain::CreateChainAndTargets() noexcept {
 Microsoft::WRL::ComPtr<IDXGIFactory4> f;
 HRESULT hr=CreateDXGIFactory2(0,IID_PPV_ARGS(&f)); if(FAILED(hr)) return Fail(hr);
 DXGI_SWAP_CHAIN_DESC1 d{}; d.Width=m_width; d.Height=m_height; d.Format=m_desc.colorFormat;
 d.SampleDesc.Count=1; d.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT; d.BufferCount=m_desc.bufferCount;
 d.Scaling=DXGI_SCALING_STRETCH; d.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
 d.AlphaMode=DXGI_ALPHA_MODE_IGNORE;
 d.Flags=(m_desc.allowTearing&&m_tearing)?DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING:0;
 Microsoft::WRL::ComPtr<IDXGISwapChain1> chain;
 hr=f->CreateSwapChainForHwnd(m_backend.Queue(),m_desc.window,&d,nullptr,nullptr,&chain);
 if(FAILED(hr)) return Fail(hr);
 hr=f->MakeWindowAssociation(m_desc.window,DXGI_MWA_NO_ALT_ENTER); if(FAILED(hr)) return Fail(hr);
 hr=chain.As(&m_chain); if(FAILED(hr)) return Fail(hr);
 m_index=m_chain->GetCurrentBackBufferIndex(); return CreateTargets();
}
bool D3D12Swapchain::CreateTargets() noexcept {
 D3D12_DESCRIPTOR_HEAP_DESC hd{}; hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV; hd.NumDescriptors=m_desc.bufferCount;
 HRESULT hr=m_backend.Device()->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&m_rtv)); if(FAILED(hr)) return Fail(hr);
 hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
 hr=m_backend.Device()->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&m_dsv)); if(FAILED(hr)) return Fail(hr);
 m_rtvStep=m_backend.Device()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
 m_dsvStep=m_backend.Device()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
 try{m_frames.clear();m_frames.resize(m_desc.bufferCount);}catch(...){ReleaseTargets();return false;}
 D3D12_HEAP_PROPERTIES heap{}; heap.Type=D3D12_HEAP_TYPE_DEFAULT; heap.CreationNodeMask=1; heap.VisibleNodeMask=1;
 D3D12_RESOURCE_DESC dd{}; dd.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D; dd.Width=m_width; dd.Height=m_height;
 dd.DepthOrArraySize=1; dd.MipLevels=1; dd.Format=m_desc.depthFormat; dd.SampleDesc.Count=1;
 dd.Layout=D3D12_TEXTURE_LAYOUT_UNKNOWN; dd.Flags=D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
 D3D12_CLEAR_VALUE cv{}; cv.Format=m_desc.depthFormat; cv.DepthStencil.Depth=1.0f;
 D3D12_DEPTH_STENCIL_VIEW_DESC dv{}; dv.Format=m_desc.depthFormat; dv.ViewDimension=D3D12_DSV_DIMENSION_TEXTURE2D;
 for(UINT i=0;i<m_desc.bufferCount;++i){
  auto& frame=m_frames[i]; hr=m_chain->GetBuffer(i,IID_PPV_ARGS(&frame.back));
  if(FAILED(hr)){ReleaseTargets();return Fail(hr);}
  m_backend.Device()->CreateRenderTargetView(frame.back.Get(),nullptr,Rtv(i));
  hr=m_backend.Device()->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&dd,
   D3D12_RESOURCE_STATE_DEPTH_WRITE,&cv,IID_PPV_ARGS(&frame.depth));
  if(FAILED(hr)){ReleaseTargets();return Fail(hr);}
  m_backend.Device()->CreateDepthStencilView(frame.depth.Get(),&dv,Dsv(i));
 }
 m_index=m_chain->GetCurrentBackBufferIndex(); return true;
}
bool D3D12Swapchain::Resize(std::uint32_t w,std::uint32_t h) noexcept {
 if(!m_backend.IsReady()||!m_backend.IsRenderThread()||!m_chain||m_deviceLost) return false;
 if(!w||!h){m_width=w;m_height=h;m_desc.width=w;m_desc.height=h;m_suspended=true;m_prepared=false;return true;}
 if(w==m_width&&h==m_height&&!m_suspended&&IsReady()) return true;
 if(!WaitForAllFrames()) return false;
 ReleaseTargets(); const UINT flags=(m_desc.allowTearing&&m_tearing)?DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING:0;
 HRESULT hr=m_chain->ResizeBuffers(m_desc.bufferCount,w,h,m_desc.colorFormat,flags);
 if(FAILED(hr)){(void)CreateTargets();return Fail(hr);}
 m_width=w;m_height=h;m_desc.width=w;m_desc.height=h;m_suspended=false;m_prepared=false;
 return CreateTargets();
}
bool D3D12Swapchain::WaitFrame(std::uint32_t i,std::uint32_t timeout) noexcept {
 if(i>=m_frames.size()||!m_fence||!m_event) return false;
 const auto value=m_frames[i].fence; if(!value) return true;
 auto completed=m_fence->GetCompletedValue();
 if(completed==(std::numeric_limits<std::uint64_t>::max)()){m_deviceLost=true;m_failure=m_backend.DeviceRemovedReason();return false;}
 if(completed>=value) return true;
 HRESULT hr=m_fence->SetEventOnCompletion(value,m_event); if(FAILED(hr)) return Fail(hr);
 if(WaitForSingleObject(m_event,timeout)!=WAIT_OBJECT_0) return false;
 completed=m_fence->GetCompletedValue();
 if(completed==(std::numeric_limits<std::uint64_t>::max)()){m_deviceLost=true;m_failure=m_backend.DeviceRemovedReason();return false;}
 return completed>=value;
}
bool D3D12Swapchain::PrepareFrame() noexcept {
 if(!IsReady()||m_suspended) return false;
 m_index=m_chain->GetCurrentBackBufferIndex(); m_prepared=WaitFrame(m_index,5000); return m_prepared;
}
bool D3D12Swapchain::RecordClear(ID3D12GraphicsCommandList* list,const float color[4],float depth) noexcept {
 if(!IsReady()||m_suspended||!m_prepared||!list||!color||m_index>=m_frames.size()) return false;
 D3D12_RESOURCE_BARRIER b{}; b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
 b.Transition.pResource=m_frames[m_index].back.Get(); b.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
 b.Transition.StateBefore=D3D12_RESOURCE_STATE_PRESENT; b.Transition.StateAfter=D3D12_RESOURCE_STATE_RENDER_TARGET;
 list->ResourceBarrier(1,&b); const auto r=Rtv(m_index),d=Dsv(m_index);
 list->OMSetRenderTargets(1,&r,FALSE,&d); list->ClearRenderTargetView(r,color,0,nullptr);
 list->ClearDepthStencilView(d,D3D12_CLEAR_FLAG_DEPTH,depth,0,0,nullptr);
 std::swap(b.Transition.StateBefore,b.Transition.StateAfter); list->ResourceBarrier(1,&b); return true;
}
bool D3D12Swapchain::SignalFrame(std::uint32_t i) noexcept {
 if(i>=m_frames.size()||m_nextFence==0) return false;
 const auto v=m_nextFence++; HRESULT hr=m_backend.Queue()->Signal(m_fence.Get(),v);
 if(FAILED(hr)) return Fail(hr); m_frames[i].fence=v; return true;
}
bool D3D12Swapchain::Present(bool vsync) noexcept {
 if(!IsReady()||m_suspended||!m_prepared) return false;
 const UINT flags=(!vsync&&m_desc.allowTearing&&m_tearing)?DXGI_PRESENT_ALLOW_TEARING:0;
 HRESULT hr=m_chain->Present(vsync?1U:0U,flags); if(FAILED(hr)) return Fail(hr);
 if(!SignalFrame(m_index)) return false;
 m_index=m_chain->GetCurrentBackBufferIndex(); m_prepared=false; return true;
}
bool D3D12Swapchain::WaitForAllFrames(std::uint32_t timeout) noexcept {
 for(std::uint32_t i=0;i<m_frames.size();++i) if(!WaitFrame(i,timeout)) return false;
 return true;
}
bool D3D12Swapchain::RecreateAfterDeviceRecovery() noexcept {
 if(!m_backend.IsReady()||!m_backend.IsRenderThread()||!m_desc.window) return false;
 const auto d=m_desc; Shutdown(); return Initialize(d);
}
bool D3D12Swapchain::Fail(HRESULT hr) noexcept {
 if(DeviceFailure(hr)){m_deviceLost=true;const HRESULT reason=m_backend.DeviceRemovedReason();m_failure=FAILED(reason)?reason:hr;}
 return false;
}
void D3D12Swapchain::ReleaseTargets() noexcept {
 for(auto& f:m_frames){f.back.Reset();f.depth.Reset();f.fence=0;}
 m_frames.clear();m_rtv.Reset();m_dsv.Reset();
}
void D3D12Swapchain::Shutdown() noexcept {
 if(m_backend.IsReady()&&m_backend.IsRenderThread()&&!m_deviceLost) (void)WaitForAllFrames();
 ReleaseTargets();m_chain.Reset();m_fence.Reset();
 if(m_event){CloseHandle(m_event);m_event=nullptr;}
 m_index=0;m_nextFence=1;m_width=m_height=0;m_tearing=false;m_suspended=false;
 m_deviceLost=false;m_prepared=false;m_failure=S_OK;
}
bool D3D12Swapchain::IsReady() const noexcept {
 return m_backend.IsReady()&&m_backend.IsRenderThread()&&m_chain&&m_fence&&m_rtv&&m_dsv&&!m_frames.empty()&&!m_deviceLost;
}
ID3D12Resource* D3D12Swapchain::CurrentBackBuffer() const noexcept {return IsReady()&&m_index<m_frames.size()?m_frames[m_index].back.Get():nullptr;}
ID3D12Resource* D3D12Swapchain::CurrentDepthBuffer() const noexcept {return IsReady()&&m_index<m_frames.size()?m_frames[m_index].depth.Get():nullptr;}
D3D12_CPU_DESCRIPTOR_HANDLE D3D12Swapchain::Rtv(std::uint32_t i) const noexcept {
 D3D12_CPU_DESCRIPTOR_HANDLE h{};if(m_rtv&&i<m_desc.bufferCount){h=m_rtv->GetCPUDescriptorHandleForHeapStart();h.ptr+=static_cast<SIZE_T>(i)*m_rtvStep;}return h;
}
D3D12_CPU_DESCRIPTOR_HANDLE D3D12Swapchain::Dsv(std::uint32_t i) const noexcept {
 D3D12_CPU_DESCRIPTOR_HANDLE h{};if(m_dsv&&i<m_desc.bufferCount){h=m_dsv->GetCPUDescriptorHandleForHeapStart();h.ptr+=static_cast<SIZE_T>(i)*m_dsvStep;}return h;
}
D3D12_CPU_DESCRIPTOR_HANDLE D3D12Swapchain::CurrentRenderTargetView() const noexcept {return IsReady()?Rtv(m_index):D3D12_CPU_DESCRIPTOR_HANDLE{};}
D3D12_CPU_DESCRIPTOR_HANDLE D3D12Swapchain::CurrentDepthStencilView() const noexcept {return IsReady()?Dsv(m_index):D3D12_CPU_DESCRIPTOR_HANDLE{};}
}
