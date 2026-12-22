#include "GPlatform/Renderer/D3D12Backend.hpp"
#include <array>
#include <cassert>
#include <cstdint>

using namespace GPlatform::Renderer;

int main() {
    D3D12Backend backend(true);
    assert(backend.Initialize());
    assert(backend.IsReady());
    IRenderBackend& contract = backend;
    assert(contract.Api() == RenderBackendApi::Direct3D12);
    assert(backend.Device() != nullptr && backend.Queue() != nullptr);

    constexpr std::array<std::uint32_t, 4> payload{11, 22, 33, 44};
    BackendResourceHandle buffer{};
    assert(backend.CreateBuffer({sizeof(payload)}, payload.data(), &buffer));
    assert(buffer && backend.GetBuffer(buffer) != nullptr);
    assert(contract.NativeResource(buffer) == backend.GetBuffer(buffer));
    const auto* mapped = static_cast<const std::uint32_t*>(backend.MappedData(buffer));
    assert(mapped && mapped[0] == payload[0] && mapped[3] == payload[3]);
    assert(backend.GetBuffer(buffer)->GetDesc().Width == sizeof(payload));

    D3D12TextureDesc textureDesc{};
    textureDesc.width = 64;
    textureDesc.height = 32;
    textureDesc.mipLevels = 1;
    textureDesc.flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    BackendResourceHandle texture{};
    assert(backend.CreateTexture(textureDesc, &texture));
    assert(backend.GetTexture(texture) != nullptr);
    assert(contract.NativeResource(texture) == backend.GetTexture(texture));

    BackendResourceHandle srvHeap{}, rtvHeap{}, dsvHeap{}, samplerHeap{};
    assert(backend.CreateDescriptorHeap({D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 4, true}, &srvHeap));
    assert(backend.CreateDescriptorHeap({D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 2, false}, &rtvHeap));
    assert(backend.CreateDescriptorHeap({D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 2, false}, &dsvHeap));
    assert(backend.CreateDescriptorHeap({D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, 2, true}, &samplerHeap));
    D3D12Descriptor descriptor{};
    assert(backend.GetDescriptor(srvHeap, 0, &descriptor) && descriptor.cpu.ptr && descriptor.gpu.ptr);
    assert(!backend.GetDescriptor(srvHeap, 4, &descriptor));
    assert(backend.CreateShaderResourceView(texture, srvHeap, 0));
    assert(backend.CreateUnorderedAccessView(texture, srvHeap, 1));
    assert(backend.CreateRenderTargetView(texture, rtvHeap, 0));

    D3D12TextureDesc depthDesc{};
    depthDesc.width = 32; depthDesc.height = 32;
    depthDesc.format = DXGI_FORMAT_D32_FLOAT;
    depthDesc.flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    BackendResourceHandle depth{};
    assert(backend.CreateTexture(depthDesc, &depth));
    assert(backend.CreateDepthStencilView(depth, dsvHeap, 0));

    D3D12_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    assert(backend.CreateSampler(samplerHeap, 0, sampler));

    Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> commandList;
    assert(SUCCEEDED(backend.Device()->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))));
    assert(SUCCEEDED(backend.Device()->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&commandList))));
    ID3D12DescriptorHeap* boundHeaps[]{backend.GetNativeDescriptorHeap(srvHeap), backend.GetNativeDescriptorHeap(samplerHeap)};
    assert(boundHeaps[0] && boundHeaps[1]);
    commandList->SetDescriptorHeaps(2, boundHeaps);
    assert(backend.TransitionResource(commandList.Get(), texture, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE));
    assert(!backend.TransitionResource(commandList.Get(), buffer, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_STATE_COPY_SOURCE));
    assert(SUCCEEDED(commandList->Close()));
    ID3D12CommandList* lists[]{commandList.Get()};
    assert(backend.Execute(lists, 1));

    // The fence protects resources used by submitted commands until completion.
    const auto submittedValue = backend.LastSubmittedFenceValue();
    assert(submittedValue != 0);
    assert(contract.RetireResource(texture));
    assert(backend.GetTexture(texture) == nullptr);
    assert(contract.RetireResource(srvHeap));
    assert(contract.RetireResource(samplerHeap));
    assert(backend.GetNativeDescriptorHeap(srvHeap) == nullptr);
    assert(contract.WaitIdle(5000));
    assert(backend.LastSubmittedFenceValue() > submittedValue);

    assert(contract.Submit());
    assert(contract.RetireResource(buffer));
    assert(backend.GetBuffer(buffer) == nullptr);
    assert(contract.WaitIdle(5000));
    assert(!contract.RetireResource(buffer));
    backend.Shutdown();
    assert(!contract.IsReady());
    return 0;
}