#include "GPlatform/Renderer/D3D12Backend.hpp"

#include <array>
#include <cassert>
#include <cstdint>

using namespace GPlatform::Renderer;

int main()
{
    D3D12Backend backend(true); // WARP keeps this lifecycle test independent of a discrete GPU.
    assert(backend.Initialize());
    assert(backend.IsReady());
    IRenderBackend& contract = backend;
    assert(contract.Api() == RenderBackendApi::Direct3D12);
    assert(backend.Device() != nullptr);
    assert(backend.Queue() != nullptr);

    constexpr std::array<std::uint32_t, 4> payload{11, 22, 33, 44};
    BackendResourceHandle buffer{};
    assert(backend.CreateBuffer({sizeof(payload)}, payload.data(), &buffer));
    assert(buffer);
    ID3D12Resource* nativeBuffer = backend.GetBuffer(buffer);
    assert(nativeBuffer != nullptr);
    assert(contract.NativeResource(buffer) == nativeBuffer);
    const auto* mapped = static_cast<const std::uint32_t*>(backend.MappedData(buffer));
    assert(mapped != nullptr);
    assert(mapped[0] == payload[0] && mapped[3] == payload[3]);
    assert(nativeBuffer->GetDesc().Width == sizeof(payload));

    // A submitted fence protects resources until all commands before it complete.
    assert(contract.Submit());
    const std::uint64_t submittedValue = backend.LastSubmittedFenceValue();
    assert(submittedValue != 0);
    assert(contract.RetireResource(buffer));
    assert(backend.GetBuffer(buffer) == nullptr);
    assert(contract.WaitIdle(5000));
    assert(backend.LastSubmittedFenceValue() > submittedValue);

    // Stale and duplicate handles must not retire a different allocation.
    assert(!contract.RetireResource(buffer));
    backend.Shutdown();
    assert(!contract.IsReady());
    return 0;
}
