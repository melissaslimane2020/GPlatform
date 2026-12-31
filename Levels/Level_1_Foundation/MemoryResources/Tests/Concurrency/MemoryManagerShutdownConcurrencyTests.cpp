#include "Engine/Memory/MemoryManager.hpp"

#include <array>
#include <atomic>
#include <cassert>
#include <thread>

int main() {
    Engine::MemoryManager manager(4096);
    assert(manager.create_arena("shutdown-barrier", 256));

    auto lease = manager.lease_arena("shutdown-barrier");
    assert(lease);
    assert(lease->capacity() == 256);

    void* allocation = manager.allocate(64);
    assert(allocation != nullptr);

    constexpr std::size_t caller_count = 4;
    std::array<std::thread, caller_count> shutdown_callers;
    std::atomic<std::size_t> completed{0};

    for (auto& caller : shutdown_callers) {
        caller = std::thread([&] {
            assert(manager.Shutdown());
            completed.fetch_add(1, std::memory_order_release);
        });
    }

    // The live lease keeps the shutdown barrier in Stopping until its owner
    // explicitly releases it. All concurrent Shutdown callers must remain
    // blocked rather than observing a partially destroyed manager.
    while (manager.state() == Engine::MemoryManager::State::Running) {
        std::this_thread::yield();
    }
    assert(manager.state() == Engine::MemoryManager::State::Stopping);
    assert(completed.load(std::memory_order_acquire) == 0);
    assert(lease->capacity() == 256);

    // New work is rejected after admission closes, while cleanup of an
    // allocation created before shutdown remains permitted.
    assert(manager.allocate(16) == nullptr);
    manager.deallocate(allocation);
    assert(manager.live_allocations() == 0);
    assert(completed.load(std::memory_order_acquire) == 0);

    lease.reset();
    for (auto& caller : shutdown_callers) {
        caller.join();
    }

    assert(completed.load(std::memory_order_acquire) == caller_count);
    assert(manager.state() == Engine::MemoryManager::State::Stopped);
    assert(manager.Shutdown()); // Repeated shutdown remains idempotent.
    assert(manager.allocate(8) == nullptr);
    assert(manager.live_allocations() == 0);
}
