#include "GPlatform/Renderer/ResourceRuntimeCache.hpp"
#include "GPlatform/Renderer/SnapshotAssetDependencyGraph.hpp"

#include <atomic>
#include <cassert>
#include <chrono>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

using namespace GPlatform::Resources;
using namespace std::chrono_literals;

int main()
{
    // Two independent parent nodes refer to the same typed dependency.
    const SnapshotGenericDependencyIdentity parentA{"mesh", "parent-a", {}};
    const SnapshotGenericDependencyIdentity parentB{"mesh", "parent-b", {}};
    const SnapshotGenericDependencyIdentity sharedTexture{"texture", "texture-shared", "rgba8"};
    const std::vector<SnapshotGenericDependencyEdge> sharedGraph{
        {parentA, sharedTexture}, {parentB, sharedTexture}};
    std::string graphError;
    assert(SnapshotAssetDependencyGraph::ValidateGenericTopology(
        sharedGraph, {8, 4}, graphError));

    ResourceRuntimeCache cache({2, 32, 1024 * 1024});
    std::atomic<unsigned> sharedLoads{0};
    const ResourceKey sharedKey{
        "texture-shared", 12, 1, 1, ResourceKind::Texture, "rgba8"};
    const auto sharedLoader = [&sharedLoads](std::stop_token) -> std::shared_ptr<const void>
    {
        ++sharedLoads;
        return std::static_pointer_cast<const void>(
            std::make_shared<const std::vector<unsigned char>>(16, 0x7f));
    };

    auto parentARequest = cache.Request(sharedKey, 16, sharedLoader);
    auto parentBRequest = cache.Request(sharedKey, 16, sharedLoader);
    assert(parentARequest.Valid() && parentBRequest.Valid());
    assert(parentARequest.RequestId() == parentBRequest.RequestId());
    assert(parentARequest.Status().Succeeded());
    assert(parentBRequest.Status().Succeeded());
    assert(sharedLoads.load() == 1);

    auto parentALease = parentARequest.TryAcquire();
    auto parentBLease = parentBRequest.TryAcquire();
    assert(parentALease && parentBLease);
    cache.SetCpuBudget(0);
    (void)cache.Trim();
    assert(cache.GetStats().resident == 1);

    // Releasing parent A cannot evict a child still leased by parent B.
    parentALease = {};
    (void)cache.Trim();
    assert(cache.GetStats().resident == 1);

    // The shared child becomes evictable only after parent B releases it.
    parentBLease = {};
    (void)cache.Trim();
    assert(cache.GetStats().resident == 0);

    cache.SetCpuBudget(1024 * 1024);

    // A project switch invalidates an in-flight parent dependency and prevents
    // its late completion from becoming resident in the new epoch.
    assert(cache.SetProjectEpoch(2));
    std::atomic<bool> oldLoadStarted{false};
    std::atomic<bool> releaseOldLoad{false};
    auto oldProjectRequest = cache.Request(
        ResourceKey{"old-project-material", 4, 1, 2, ResourceKind::Material, "embedded"},
        sizeof(int),
        [&](std::stop_token) -> std::shared_ptr<const void>
        {
            oldLoadStarted.store(true);
            while (!releaseOldLoad.load()) std::this_thread::sleep_for(1ms);
            return std::static_pointer_cast<const void>(std::make_shared<const int>(4));
        });
    assert(oldProjectRequest.Valid());
    for (int attempt = 0; attempt < 1000 && !oldLoadStarted.load(); ++attempt)
        std::this_thread::sleep_for(1ms);
    assert(oldLoadStarted.load());

    assert(cache.SetProjectEpoch(3));
    const auto oldStatus = oldProjectRequest.TryStatus();
    assert(oldStatus && oldStatus->state == ResourceState::Stale);
    assert(!oldProjectRequest.TryAcquire());
    releaseOldLoad.store(true);
    for (int attempt = 0; attempt < 1000 && cache.GetStats().staleCompletions == 0; ++attempt)
        std::this_thread::sleep_for(1ms);
    assert(cache.GetStats().staleCompletions == 1);

    auto newProjectRequest = cache.Request(
        ResourceKey{"new-project-material", 1, 1, 3, ResourceKind::Material, "embedded"},
        sizeof(int),
        [](std::stop_token) -> std::shared_ptr<const void>
        { return std::static_pointer_cast<const void>(std::make_shared<const int>(9)); });
    assert(newProjectRequest.Valid());
    assert(newProjectRequest.Status().Succeeded());
    assert(*newProjectRequest.TryAcquire().As<int>() == 9);

    cache.Shutdown();
    return 0;
}
