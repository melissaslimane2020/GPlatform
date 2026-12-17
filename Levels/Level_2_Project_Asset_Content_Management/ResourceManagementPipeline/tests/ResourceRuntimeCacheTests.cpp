#include "GPlatform/Renderer/ResourceRuntimeCache.hpp"

#include <atomic>
#include <cassert>
#include <chrono>
#include <memory>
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
    assert(first.Status().Succeeded());
    assert(second.Status().Succeeded());
    assert(loadCount.load() == 1);

    auto lease = first.TryAcquire();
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

    auto invalid = cache.Request(ResourceKey{}, 0, loader);
    assert(invalid.Valid());
    assert(invalid.Status().error == ResourceError::InvalidKey);

    cache.Shutdown();
    cache.Shutdown();
    assert(cache.GetStats().resident == 0);
    return 0;
}
