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
    assert(backend.Api() == RenderBackendApi::Direct3D12);
    assert(backend.Device() != nullptr);
    assert(backend.Queue() != nullptr);

    constexpr std::array<std::uint32_t, 4> payload{11, 22, 33, 44};
    BackendResourceHandle buffer{};
    assert(backend.CreateBuffer({sizeof(payload)}, payload.data(), &buffer));
    assert(buffer);
    ID3D12Resource* nativeBuffer = backend.GetBuffer(buffer);
    assert(nativeBuffer != nullptr);
    assert(nativeBuffer->GetDesc().Width == sizeof(payload));

    // A submitted fence protects resources until all commands before it complete.
    assert(backend.Submit());
    const std::uint64_t submittedValue = backend.LastSubmittedFenceValue();
    assert(submittedValue != 0);
    assert(backend.RetireResource(buffer));
    assert(backend.GetBuffer(buffer) == nullptr);
    assert(backend.WaitIdle(5000));
    assert(backend.LastSubmittedFenceValue() > submittedValue);

    // Stale and duplicate handles must not retire a different allocation.
    assert(!backend.RetireResource(buffer));
    backend.Shutdown();
    assert(!backend.IsReady());
    return 0;
}
