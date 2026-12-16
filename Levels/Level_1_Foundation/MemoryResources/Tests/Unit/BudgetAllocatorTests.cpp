#include "Engine/Memory/Allocator.hpp"
#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <thread>
#include <new>
#include <vector>

class ThrowingAllocator final : public Engine::IAllocator {
public:
    void* allocate(std::size_t, std::size_t) override { throw std::bad_alloc(); }
    void deallocate(void*, std::size_t, std::size_t) noexcept override {}
};

int main() {
    {
        ThrowingAllocator failing;
        Engine::BudgetAllocator budget(failing, 128);
        assert(budget.allocate(32) == nullptr);
        assert(budget.live_bytes() == 0);
        assert(budget.live_allocations() == 0);
        assert(budget.limit() == 128);
    }
    Engine::HeapAllocator heap;
    {
        Engine::BudgetAllocator budget(heap, 128);
        void* first = budget.allocate(80);
        assert(first != nullptr);
        assert(budget.live_bytes() == 80);
        assert(budget.peak_bytes() == 80);
        assert(budget.live_allocations() == 1);
        assert(budget.allocate(64) == nullptr);
        assert(!budget.set_limit(64));
        budget.deallocate(first);
        assert(budget.live_bytes() == 0);
        assert(budget.live_allocations() == 0);
        assert(budget.set_limit(64));
        assert(budget.limit() == 64);

        void* aligned = budget.allocate(32, 64);
        assert(aligned != nullptr);
        assert(reinterpret_cast<std::uintptr_t>(aligned) % 64 == 0);
        assert(budget.allocate(40) == nullptr);
        budget.deallocate(aligned);
        budget.deallocate(aligned); // Duplicate frees must be harmless.
        assert(budget.live_bytes() == 0);
        assert(budget.live_allocations() == 0);
        assert(budget.peak_bytes() == 80);
    }

    {
        constexpr std::size_t limit = 4096;
        Engine::BudgetAllocator budget(heap, limit);
        std::atomic<std::size_t> successful{0};
        std::vector<std::thread> workers;
        for (int worker = 0; worker < 8; ++worker) {
            workers.emplace_back([&, worker] {
                for (int i = 0; i < 2000; ++i) {
                    const std::size_t bytes = 16 + static_cast<std::size_t>((i + worker) % 8) * 16;
                    if (void* p = budget.allocate(bytes)) {
                        successful.fetch_add(1, std::memory_order_relaxed);
                        budget.deallocate(p);
                    }
                    assert(budget.live_bytes() <= limit);
                }
            });
        }
        for (auto& worker : workers) worker.join();
        assert(successful.load(std::memory_order_relaxed) > 0);
        assert(budget.live_bytes() == 0);
        assert(budget.live_allocations() == 0);
        assert(budget.peak_bytes() <= limit);
    }
    return 0;
}
