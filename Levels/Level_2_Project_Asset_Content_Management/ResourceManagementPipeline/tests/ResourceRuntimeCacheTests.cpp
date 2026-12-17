#include "GPlatform/Renderer/ResourceRuntimeCache.hpp"

#include <atomic>
#include <cassert>
#include <chrono>
#include <memory>
#include <optional>
#include <thread>

using namespace GPlatform::Resources;
using namespace std::chrono_literals;

int main()
{
    ResourceRuntimeCache cache({2, 16, 1024 * 1024});
    std::atomic<unsigned> loadCount{0};
    ResourceKey key{"mesh-guid-001", 7, 3, 1, ResourceKind::Mesh, "desktop-high"};

    const auto loader = [&loadCount](std::stop_token token) -> std::shared_ptr<const void>
    {
        ++loadCount;
        for (int i = 0; i < 5 && !token.stop_requested(); ++i)
            std::this_thread::sleep_for(2ms);
        if (token.stop_requested()) return {};
        return std::static_pointer_cast<const void>(std::make_shared<const int>(42));
    };

    auto first = cache.Request(key, sizeof(int), loader, ResourcePriority::Visible);
    auto second = cache.Request(key, sizeof(int), loader, ResourcePriority::Critical);
    assert(first.Valid() && second.Valid());
    assert(first.RequestId() == second.RequestId());
    first.CancelConsumer();
    assert(second.Status().Succeeded());
    assert(second.Status().Succeeded());
    assert(loadCount.load() == 1);

    assert(!first.TryAcquire());
    auto lease = second.TryAcquire();
    assert(lease);
    const auto value = lease.As<int>();
    assert(value && *value == 42);

    const auto stats = cache.GetStats();
    assert(stats.resident == 1);
    assert(stats.cpuResidentBytes == sizeof(int));
    assert(stats.deduplicatedRequests == 1);

    assert(cache.SetProjectEpoch(2));
    assert(!cache.SetProjectEpoch(2));
    assert(lease.As<int>() && *lease.As<int>() == 42);

    ResourceKey nextKey{"mesh-guid-001", 8, 3, 2, ResourceKind::Mesh, "desktop-high"};
    auto next = cache.Request(nextKey, sizeof(int),
        [](std::stop_token) -> std::shared_ptr<const void>
        { return std::static_pointer_cast<const void>(std::make_shared<const int>(84)); });
    assert(next.Valid());
    assert(next.Status().Succeeded());
    assert(*next.TryAcquire().As<int>() == 84);

    ResourceKey retryKey{"retry-guid", 1, 1, 2, ResourceKind::Texture, "rgba8"};
    auto failed = cache.Request(retryKey, 0,
        [](std::stop_token) -> std::shared_ptr<const void> { return {}; });
    assert(failed.Valid());
    assert(failed.Status().error == ResourceError::EmptyPayload);
    auto retried = cache.Request(retryKey, sizeof(int),
        [](std::stop_token) -> std::shared_ptr<const void>
        { return std::static_pointer_cast<const void>(std::make_shared<const int>(9)); });
    assert(retried.Valid() && retried.RequestId() != failed.RequestId());
    assert(retried.Status().Succeeded());

    // Two parent resources share one independently cached dependency. Each parent
    // owns a lease, so releasing either parent cannot make the child evictable.
    assert(cache.SetProjectEpoch(3));
    std::atomic<unsigned> dependencyLoads{0};
    ResourceKey sharedTexture{"shared-texture-guid", 4, 1, 3, ResourceKind::Texture, "rgba8"};
    const auto textureLoader = [&dependencyLoads](std::stop_token) -> std::shared_ptr<const void>
    {
        ++dependencyLoads;
        return std::static_pointer_cast<const void>(std::make_shared<const int>(17));
    };
    auto parentOneDependency = cache.Request(sharedTexture, sizeof(int), textureLoader);
    auto parentTwoDependency = cache.Request(sharedTexture, sizeof(int), textureLoader);
    assert(parentOneDependency.Valid() && parentTwoDependency.Valid());
    assert(parentOneDependency.RequestId() == parentTwoDependency.RequestId());
    assert(parentOneDependency.Status().Succeeded() && parentTwoDependency.Status().Succeeded());
    assert(dependencyLoads.load() == 1);
    auto parentOneLease = parentOneDependency.TryAcquire();
    auto parentTwoLease = parentTwoDependency.TryAcquire();
    assert(parentOneLease && parentTwoLease);

    ResourceKey firstMaterialVariant{"shared-mtl-guid", 4, 1, 3, ResourceKind::Material, "First"};
    ResourceKey secondMaterialVariant{"shared-mtl-guid", 4, 1, 3, ResourceKind::Material, "Second"};
    const auto materialLoader = [](std::stop_token) -> std::shared_ptr<const void>
    { return std::static_pointer_cast<const void>(std::make_shared<const int>(23)); };
    auto firstVariantRequest = cache.Request(firstMaterialVariant, sizeof(int), materialLoader);
    auto secondVariantRequest = cache.Request(secondMaterialVariant, sizeof(int), materialLoader);
    assert(firstVariantRequest.Valid() && secondVariantRequest.Valid());
    assert(firstVariantRequest.RequestId() != secondVariantRequest.RequestId());
    assert(firstVariantRequest.Status().Succeeded() && secondVariantRequest.Status().Succeeded());

    cache.SetCpuBudget(0);
    (void)cache.Trim();
    assert(cache.GetStats().resident == 1);
    parentOneLease = {};
    (void)cache.Trim();
    assert(cache.GetStats().resident == 1);
    parentTwoLease = {};
    (void)cache.Trim();
    assert(cache.GetStats().resident == 0);

    // A project switch invalidates in-flight publication. The old worker may
    // finish, but its payload must never become resident in the new epoch.
    assert(cache.SetProjectEpoch(4));
    std::atomic<bool> staleLoadStarted{false};
    std::atomic<bool> releaseStaleLoad{false};
    auto staleRequest = cache.Request(
        ResourceKey{"stale-project-resource", 1, 1, 4, ResourceKind::Mesh, {}}, sizeof(int),
        [&](std::stop_token) -> std::shared_ptr<const void>
        {
            staleLoadStarted.store(true);
            while (!releaseStaleLoad.load()) std::this_thread::sleep_for(1ms);
            return std::static_pointer_cast<const void>(std::make_shared<const int>(99));
        });
    assert(staleRequest.Valid());
    for (int attempt = 0; attempt < 1000 && !staleLoadStarted.load(); ++attempt)
        std::this_thread::sleep_for(1ms);
    assert(staleLoadStarted.load());
    assert(cache.SetProjectEpoch(5));
    const auto staleStatus = staleRequest.TryStatus();
    assert(staleStatus && staleStatus->state == ResourceState::Stale);
    assert(!staleRequest.TryAcquire());
    releaseStaleLoad.store(true);
    for (int attempt = 0; attempt < 1000 && cache.GetStats().staleCompletions == 0; ++attempt)
        std::this_thread::sleep_for(1ms);
    assert(cache.GetStats().staleCompletions == 1);

    // Cancelling one deduplicated consumer must not stop work still needed by
    // another consumer of the same resource key.
    std::atomic<bool> sharedLoadStarted{false};
    std::atomic<bool> releaseSharedLoad{false};
    const ResourceKey sharedCancelKey{"shared-cancel-resource", 1, 1, 5, ResourceKind::Texture, {}};
    auto consumerOne = cache.Request(sharedCancelKey, sizeof(int),
        [&](std::stop_token token) -> std::shared_ptr<const void>
        {
            sharedLoadStarted.store(true);
            while (!releaseSharedLoad.load() && !token.stop_requested())
                std::this_thread::sleep_for(1ms);
            if (token.stop_requested()) return {};
            return std::static_pointer_cast<const void>(std::make_shared<const int>(51));
        });
    auto consumerTwo = cache.Request(sharedCancelKey, sizeof(int),
        [](std::stop_token) -> std::shared_ptr<const void>
        { return std::static_pointer_cast<const void>(std::make_shared<const int>(52)); });
    assert(consumerOne.RequestId() == consumerTwo.RequestId());
    consumerOne.CancelConsumer();
    for (int attempt = 0; attempt < 1000 && !sharedLoadStarted.load(); ++attempt)
        std::this_thread::sleep_for(1ms);
    assert(sharedLoadStarted.load());
    releaseSharedLoad.store(true);
    assert(consumerTwo.Status().Succeeded());

    // With no remaining subscribers, cancellation reaches the active loader.
    std::atomic<bool> soloLoadStarted{false};
    std::atomic<bool> stopCallbackRan{false};
    auto soloConsumer = cache.Request(
        ResourceKey{"solo-cancel-resource", 1, 1, 5, ResourceKind::Texture, {}}, sizeof(int),
        [&](std::stop_token token) -> std::shared_ptr<const void>
        {
            std::stop_callback callback(token, [&]
            {
                (void)cache.GetStats(); // Re-enter the cache from a stop callback.
                stopCallbackRan.store(true);
            });
            soloLoadStarted.store(true);
            while (!token.stop_requested()) std::this_thread::sleep_for(1ms);
            return {};
        });
    for (int attempt = 0; attempt < 1000 && !soloLoadStarted.load(); ++attempt)
        std::this_thread::sleep_for(1ms);
    assert(soloLoadStarted.load());
    soloConsumer.CancelConsumer();
    std::optional<ResourceStatus> soloStatus;
    for (int attempt = 0; attempt < 1000 && !soloStatus; ++attempt)
    {
        soloStatus = soloConsumer.TryStatus();
        if (!soloStatus) std::this_thread::sleep_for(1ms);
    }
    assert(soloStatus && soloStatus->state == ResourceState::Cancelled);
    assert(stopCallbackRan.load());

    // A new consumer arriving after the previous final consumer cancelled must
    // start a fresh request rather than attach to an already-stopped worker.
    std::atomic<bool> abandonedLoadStarted{false};
    auto abandonedConsumer = cache.Request(
        ResourceKey{"abandoned-retry-resource", 1, 1, 5, ResourceKind::Texture, {}}, sizeof(int),
        [&](std::stop_token token) -> std::shared_ptr<const void>
        {
            abandonedLoadStarted.store(true);
            while (!token.stop_requested()) std::this_thread::sleep_for(1ms);
            return {};
        });
    for (int attempt = 0; attempt < 1000 && !abandonedLoadStarted.load(); ++attempt)
        std::this_thread::sleep_for(1ms);
    assert(abandonedLoadStarted.load());
    abandonedConsumer.CancelConsumer();
    auto replacementConsumer = cache.Request(
        ResourceKey{"abandoned-retry-resource", 1, 1, 5, ResourceKind::Texture, {}}, sizeof(int),
        [](std::stop_token) -> std::shared_ptr<const void>
        { return std::static_pointer_cast<const void>(std::make_shared<const int>(73)); });
    assert(replacementConsumer.RequestId() != abandonedConsumer.RequestId());
    assert(replacementConsumer.Status().Succeeded());
    std::optional<ResourceStatus> abandonedStatus;
    for (int attempt = 0; attempt < 1000 && !abandonedStatus; ++attempt)
    {
        abandonedStatus = abandonedConsumer.TryStatus();
        if (!abandonedStatus) std::this_thread::sleep_for(1ms);
    }
    assert(abandonedStatus && abandonedStatus->state == ResourceState::Cancelled);

    auto invalid = cache.Request(ResourceKey{}, 0, loader);
    assert(invalid.Valid());
    assert(invalid.Status().error == ResourceError::InvalidKey);

    cache.Shutdown();
    cache.Shutdown();
    assert(cache.GetStats().resident == 0);
    return 0;
}
