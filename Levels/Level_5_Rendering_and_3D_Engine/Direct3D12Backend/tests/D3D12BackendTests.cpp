#include "GPlatform/Renderer/D3D12Backend.hpp"
#include "GPlatform/Renderer/D3D12Swapchain.hpp"
#include <array>
#include <cassert>
#include <cstdint>

using namespace GPlatform::Renderer;

namespace {
LRESULT CALLBACK TestWindowProc(HWND window,UINT message,WPARAM w,LPARAM l) {
    return DefWindowProcW(window,message,w,l);
}
bool ClearAndPresent(D3D12Backend& backend,D3D12Swapchain& chain) {
    if(!chain.PrepareFrame()) return false;
    Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list;
    if(FAILED(backend.Device()->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator)))) return false;
    if(FAILED(backend.Device()->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&list)))) return false;
    const float color[4]{0.08f,0.12f,0.2f,1.0f};
    if(!chain.RecordClear(list.Get(),color)) return false;
    if(FAILED(list->Close())) return false;
    ID3D12CommandList* commands[]{list.Get()};
    return backend.Execute(commands,1)&&chain.Present(false);
}
}
int main() {
    D3D12Backend backend(true);
    assert(backend.Initialize()&&backend.IsReady());
    IRenderBackend& contract=backend;
    assert(contract.Api()==RenderBackendApi::Direct3D12);
    assert(backend.Device()!=nullptr&&backend.Queue()!=nullptr&&backend.IsRenderThread());

    constexpr std::array<std::uint32_t,4> payload{11,22,33,44};
    BackendResourceHandle buffer{};
    assert(backend.CreateBuffer({sizeof(payload)},payload.data(),&buffer));
    assert(buffer&&backend.GetBuffer(buffer)!=nullptr);
    const auto* mapped=static_cast<const std::uint32_t*>(backend.MappedData(buffer));
    assert(mapped&&mapped[0]==payload[0]&&mapped[3]==payload[3]);

    D3D12TextureDesc td{};td.width=64;td.height=32;
    td.flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET|D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    BackendResourceHandle texture{};assert(backend.CreateTexture(td,&texture));
    BackendResourceHandle srv{},rtv{};
    assert(backend.CreateDescriptorHeap({D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,2,true},&srv));
    assert(backend.CreateDescriptorHeap({D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1,false},&rtv));
    D3D12Descriptor descriptor{};assert(backend.GetDescriptor(srv,0,&descriptor)&&descriptor.cpu.ptr&&descriptor.gpu.ptr);
    assert(!backend.GetDescriptor(srv,2,&descriptor));
    assert(backend.CreateShaderResourceView(texture,srv,0));
    assert(backend.CreateRenderTargetView(texture,rtv,0));

    WNDCLASSEXW wc{};wc.cbSize=sizeof(wc);wc.lpfnWndProc=TestWindowProc;
    wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"GPlatformD3D12SwapchainTest";
    const ATOM atom=RegisterClassExW(&wc);assert(atom!=0);
    HWND window=CreateWindowExW(0,wc.lpszClassName,L"GPlatform D3D12 presentation test",
        WS_OVERLAPPEDWINDOW,0,0,640,480,nullptr,nullptr,wc.hInstance,nullptr);
    assert(window!=nullptr);
    D3D12Swapchain chain(backend);
    assert(chain.Initialize({window,640,480,3,DXGI_FORMAT_R8G8B8A8_UNORM,DXGI_FORMAT_D32_FLOAT,true}));
    assert(chain.IsReady()&&chain.CurrentBackBuffer()&&chain.CurrentDepthBuffer());
    assert(chain.CurrentRenderTargetView().ptr&&chain.CurrentDepthStencilView().ptr);
    assert(ClearAndPresent(backend,chain));
    assert(ClearAndPresent(backend,chain));
    assert(chain.WaitForAllFrames());
    assert(chain.Resize(800,600));
    assert(chain.Width()==800&&chain.Height()==600);
    assert(ClearAndPresent(backend,chain));
    assert(chain.Resize(0,0)&&chain.IsSuspended());
    assert(!chain.PrepareFrame());
    assert(chain.Resize(640,480)&&!chain.IsSuspended());
    assert(ClearAndPresent(backend,chain));
    assert(chain.WaitForAllFrames());
    chain.Shutdown();
    const auto oldGeneration=backend.DeviceGeneration();
    assert(backend.RecoverDevice());
    assert(backend.DeviceGeneration()>oldGeneration);
    assert(backend.GetTexture(texture)==nullptr&&backend.GetBuffer(buffer)==nullptr);
    assert(!contract.RetireResource(texture));
    assert(chain.RecreateAfterDeviceRecovery());
    assert(chain.IsReady()&&ClearAndPresent(backend,chain));
    assert(chain.WaitForAllFrames());
    chain.Shutdown();
    DestroyWindow(window);UnregisterClassW(wc.lpszClassName,wc.hInstance);
    backend.Shutdown();assert(!contract.IsReady());
    return 0;
}
