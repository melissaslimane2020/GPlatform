#include "Engine/Memory/ResourceGovernor.hpp"
#include <atomic>
#include <cassert>
#include <limits>
#include <thread>
#include <vector>

int main() {
    using namespace Engine;
    ResourceGovernor governor(1024);
    assert(governor.set_category_limit("textures", 700));
    assert(governor.set_category_limit("geometry", 512));
    auto first = governor.try_reserve("textures", 600);
    assert(first && governor.global_snapshot().used == 600);
    assert(!governor.try_reserve("textures", 101));
    assert(!governor.set_category_limit("textures", 599));
    first->reset();
    assert(governor.global_snapshot().used == 0);
    auto boundary = governor.try_reserve("geometry", std::numeric_limits<std::size_t>::max());
    assert(!boundary);

    HeapAllocator heap;
    GovernedAllocator allocator(heap, governor, "textures");
    void* a = allocator.allocate(256, 64);
    assert(a && governor.category_snapshot("textures")->used == 256);
    assert(allocator.allocate(500) == nullptr);
    allocator.deallocate(a);
    allocator.deallocate(a);
    assert(allocator.live_allocations() == 0);
    assert(governor.category_snapshot("textures")->used == 0);

    constexpr int threads = 8;
    constexpr int attempts = 500;
    ResourceGovernor concurrent(4096);
    assert(concurrent.set_category_limit("workers", 4096));
    std::atomic<int> accepted{0};
    std::vector<std::thread> workers;
    for (int t = 0; t < threads; ++t) workers.emplace_back([&] {
        for (int i = 0; i < attempts; ++i) {
            auto lease = concurrent.try_reserve("workers", 1);
            if (lease) { ++accepted; std::this_thread::yield(); }
        }
    });
    for (auto& worker : workers) worker.join();
    assert(accepted == threads * attempts);
    assert(concurrent.global_snapshot().used == 0);

    ResourceGovernor recovery(64);
    assert(recovery.set_category_limit("cache", 64));
    auto held = recovery.try_reserve("cache", 64);
    assert(held);
    assert(!recovery.try_reserve("cache", 1));
    assert(!recovery.set_global_limit(63));
    held.reset();
    assert(recovery.try_reserve("cache", 64));
    return 0;
}
