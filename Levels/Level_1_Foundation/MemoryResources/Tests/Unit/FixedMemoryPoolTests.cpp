#include "GPlatform/Audio/FixedMemoryPool.hpp"
#include "Engine/Memory/Allocator.hpp"

#include <array>
#include <atomic>
#include <cassert>
#include <cstdint>
#include <limits>
#include <thread>
#include <vector>

using GPlatform::Audio::FixedMemoryPool;

int main() {
    {
        FixedMemoryPool pool;
        assert(!pool.IsInitialized());
        assert(pool.Reset());
        assert(!pool.Initialize(0, 1));
        assert(!pool.Initialize(16, 0));
        assert(!pool.Initialize(16, FixedMemoryPool::MaxBlocks + 1));
        assert(!pool.Initialize(16, 2, 1));
        assert(!pool.Initialize(16, 2, 3));
        assert(!pool.Initialize(std::numeric_limits<std::size_t>::max(), 2, 64));
        assert(pool.Initialize(33, 4, 64));
        assert(pool.IsInitialized());
        assert(pool.BlockSize() == 33);
        assert(pool.Alignment() == 64);
        assert(pool.Capacity() == 4);
        assert(pool.UsedBlocks() == 0 && pool.AvailableBlocks() == 4);

        std::array<void*, 4> blocks{};
        for (auto& block : blocks) {
            block = pool.TryAcquire();
            assert(block != nullptr);
            assert(reinterpret_cast<std::uintptr_t>(block) % 64 == 0);
            assert(pool.Contains(block));
        }
        assert(pool.TryAcquire() == nullptr);
        assert(pool.UsedBlocks() == 4 && pool.AvailableBlocks() == 0);
        assert(!pool.Reset()); // Checked-out blocks keep the backing store alive.
        assert(!pool.Release(nullptr));
        assert(!pool.Release(reinterpret_cast<void*>(std::uintptr_t{1})));
        assert(!pool.Contains(static_cast<std::byte*>(blocks[0]) + 1));
        assert(!pool.Release(static_cast<std::byte*>(blocks[0]) + 1));
        int foreign = 0;
        assert(!pool.Contains(&foreign));
        assert(!pool.Release(&foreign));

        for (void* block : blocks) assert(pool.Release(block));
        assert(pool.UsedBlocks() == 0 && pool.AvailableBlocks() == 4);
        assert(!pool.Release(blocks[0])); // Double release is rejected.
        assert(pool.Reset());
        assert(!pool.IsInitialized());
        assert(pool.Capacity() == 0 && pool.BlockSize() == 0);
    }

    {
        FixedMemoryPool pool;
        assert(pool.Initialize(128, FixedMemoryPool::MaxBlocks, 128));
        std::array<void*, FixedMemoryPool::MaxBlocks> blocks{};
        for (auto& block : blocks) assert((block = pool.TryAcquire()) != nullptr);
        assert(pool.TryAcquire() == nullptr);
        assert(pool.UsedBlocks() == FixedMemoryPool::MaxBlocks);
        for (void* block : blocks) assert(pool.Release(block));
        assert(pool.Reset());
    }

    // Backing storage can be charged to a caller-owned budget without
    // introducing allocation or fallback into TryAcquire/Release.
    {
        Engine::HeapAllocator heap;
        Engine::BudgetAllocator budget(heap, 512);
        FixedMemoryPool pool;
        assert(pool.Initialize(33, 4, 64, budget));
        assert(budget.live_bytes() == 256);
        void* block = pool.TryAcquire();
        assert(block != nullptr);
        assert(!pool.Reset()); // Checked-out block prevents reclamation.
        assert(pool.Release(block));
        assert(pool.Reset());
        assert(budget.live_bytes() == 0);
    }

    // Concurrent clients repeatedly acquire and release real pool blocks.
    {
        FixedMemoryPool pool;
        constexpr std::size_t capacity = 32;
        assert(pool.Initialize(64, capacity, 64));
        std::atomic<bool> failed{false};
        std::atomic<std::uint64_t> completed{0};
        std::vector<std::thread> workers;
        for (int worker = 0; worker < 8; ++worker) {
            workers.emplace_back([&] {
                for (int iteration = 0; iteration < 2000; ++iteration) {
                    void* block = nullptr;
                    for (int attempt = 0; attempt < 4096 && block == nullptr; ++attempt) {
                        block = pool.TryAcquire();
                        if (block == nullptr) std::this_thread::yield();
                    }
                    if (block == nullptr) {
                        failed.store(true, std::memory_order_relaxed);
                        continue;
                    }
                    if (!pool.Contains(block) || !pool.Release(block))
                        failed.store(true, std::memory_order_relaxed);
                    else
                        completed.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }
        for (auto& worker : workers) worker.join();
        assert(!failed.load(std::memory_order_relaxed));
        assert(completed.load(std::memory_order_relaxed) == 16000);
        assert(pool.UsedBlocks() == 0);
        assert(pool.AvailableBlocks() == capacity);
        assert(pool.Reset());
    }
    return 0;
}
