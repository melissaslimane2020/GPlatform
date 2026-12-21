#include "GPlatform/Audio/FixedMemoryPool.hpp"
#include "Engine/Memory/Allocator.hpp"

#include <array>
#include <atomic>
#include <cassert>
#include <cstdint>
#include <string>
#if defined(_WIN32)
#include <process.h>
#else
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#include <limits>
#include <thread>
#include <vector>

using GPlatform::Audio::FixedMemoryPool;

class BlockingAllocator final : public Engine::IAllocator {
    Engine::HeapAllocator heap_;
public:
    std::atomic<bool> block_allocate{false};
    std::atomic<bool> block_deallocate{false};
    std::atomic<bool> entered{false};
    std::atomic<bool> proceed{false};

    void* allocate(std::size_t bytes, std::size_t alignment) override {
        if (block_allocate.load(std::memory_order_acquire)) {
            entered.store(true, std::memory_order_release);
            while (!proceed.load(std::memory_order_acquire)) std::this_thread::yield();
        }
        return heap_.allocate(bytes, alignment);
    }

    void deallocate(void* pointer, std::size_t bytes,
                    std::size_t alignment) noexcept override {
        if (block_deallocate.load(std::memory_order_acquire)) {
            entered.store(true, std::memory_order_release);
            while (!proceed.load(std::memory_order_acquire)) std::this_thread::yield();
        }
        heap_.deallocate(pointer, bytes, alignment);
    }
};

int main(int argc, char** argv) {
    // Child mode: an outstanding block at destruction must terminate the process.
    // The parent launches this executable as a subprocess so the expected
    // fail-fast cannot terminate the main test runner.
    if (argc == 2 && std::string(argv[1]) == "--destroy-with-outstanding-block") {
        FixedMemoryPool pool;
        if (!pool.Initialize(32, 1)) return 0;
        if (pool.TryAcquire() == nullptr) return 0;
        return 0; // The destructor must terminate before this return completes.
    }

    {
#if defined(_WIN32)
        const intptr_t childStatus = _spawnl(_P_WAIT, argv[0], argv[0],
            "--destroy-with-outstanding-block", static_cast<const char*>(nullptr));
        assert(childStatus != -1 && childStatus != 0);
#else
        const pid_t child = fork();
        assert(child >= 0);
        if (child == 0) {
            execl(argv[0], argv[0], "--destroy-with-outstanding-block",
                static_cast<char*>(nullptr));
            _exit(127);
        }
        int childStatus = 0;
        assert(waitpid(child, &childStatus, 0) == child);
        assert(WIFSIGNALED(childStatus) ||
            (WIFEXITED(childStatus) && WEXITSTATUS(childStatus) != 0 && WEXITSTATUS(childStatus) != 127));
#endif
    }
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

    // Callback operations are rejected while control-thread initialization
    // or reset owns the operation gate.
    {
        BlockingAllocator upstream;
        FixedMemoryPool pool;
        upstream.block_allocate.store(true, std::memory_order_release);
        bool initialized = false;
        std::thread initializer([&] {
            initialized = pool.Initialize(32, 2, 64, upstream);
        });
        while (!upstream.entered.load(std::memory_order_acquire)) std::this_thread::yield();
        assert(pool.TryAcquire() == nullptr);
        upstream.proceed.store(true, std::memory_order_release);
        initializer.join();
        assert(initialized && pool.IsInitialized());

        upstream.entered.store(false, std::memory_order_release);
        upstream.proceed.store(false, std::memory_order_release);
        upstream.block_allocate.store(false, std::memory_order_release);
        upstream.block_deallocate.store(true, std::memory_order_release);
        bool reset = false;
        std::thread resetter([&] { reset = pool.Reset(); });
        while (!upstream.entered.load(std::memory_order_acquire)) std::this_thread::yield();
        assert(pool.TryAcquire() == nullptr);
        upstream.proceed.store(true, std::memory_order_release);
        resetter.join();
        assert(reset && !pool.IsInitialized());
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
