#include "Engine/Memory/Allocator.hpp"
#include "Engine/Memory/EngineResourceGovernor.hpp"
#include "Engine/Memory/Resources/ResourceManager.hpp"

#include <cassert>
#include <functional>
#include <cstddef>
#include <memory_resource>
#include <new>
#include <stdexcept>

namespace {
class FaultAllocator final : public Engine::IAllocator {
    Engine::HeapAllocator heap_;
    std::size_t calls_{};
    std::size_t fail_call_{};
    bool throw_on_failure_{};
    std::size_t live_{};
public:
    void fail_on(std::size_t call, bool should_throw = false) noexcept {
        calls_ = 0;
        fail_call_ = call;
        throw_on_failure_ = should_throw;
    }
    void disable_failure() noexcept { calls_ = fail_call_ = 0; }
    std::size_t live_allocations() const noexcept { return live_; }
    void* allocate(std::size_t bytes, std::size_t alignment) override {
        ++calls_;
        if (fail_call_ != 0 && calls_ == fail_call_) {
            if (throw_on_failure_) throw std::bad_alloc{};
            return nullptr;
        }
        void* pointer = heap_.allocate(bytes, alignment);
        if (pointer) ++live_;
        return pointer;
    }
    void deallocate(void* pointer, std::size_t bytes,
                    std::size_t alignment) noexcept override {
        if (!pointer) return;
        heap_.deallocate(pointer, bytes, alignment);
        assert(live_ != 0);
        --live_;
    }
};

class ReentrantAllocator final : public Engine::IAllocator {
    Engine::HeapAllocator heap_;
public:
    std::function<void()> on_deallocate;
    void* allocate(std::size_t bytes, std::size_t alignment) override {
        return heap_.allocate(bytes, alignment);
    }
    void deallocate(void* pointer, std::size_t bytes,
                    std::size_t alignment) noexcept override {
        if (on_deallocate) on_deallocate();
        heap_.deallocate(pointer, bytes, alignment);
    }
};

class FaultMemoryResource final : public std::pmr::memory_resource {
    std::size_t calls_{};
    std::size_t fail_call_{};
    std::size_t live_bytes_{};
protected:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override {
        ++calls_;
        if (fail_call_ != 0 && calls_ == fail_call_) throw std::bad_alloc{};
        void* pointer = ::operator new(bytes, std::align_val_t(alignment));
        live_bytes_ += bytes;
        return pointer;
    }
    void do_deallocate(void* pointer, std::size_t bytes,
                       std::size_t alignment) override {
        live_bytes_ -= bytes;
        ::operator delete(pointer, std::align_val_t(alignment));
    }
    bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
        return this == &other;
    }
public:
    void fail_on(std::size_t call) noexcept { calls_ = 0; fail_call_ = call; }
    void disable_failure() noexcept { calls_ = fail_call_ = 0; }
    std::size_t live_bytes() const noexcept { return live_bytes_; }
};

struct CountedResource {
    explicit CountedResource(int& constructed, int& destroyed)
        : constructed_(constructed), destroyed_(destroyed) { ++constructed_; }
    ~CountedResource() { ++destroyed_; }
    int& constructed_;
    int& destroyed_;
};
}

int main() {
    // Allocator wrappers must convert a throwing upstream allocation into a
    // normal allocation failure, without retaining governor reservations.
    {
        FaultAllocator upstream;
        upstream.fail_on(1, true);
        Engine::TrackingAllocator tracking(upstream);
        assert(tracking.allocate(64) == nullptr);
        assert(tracking.live_allocations() == 0);
        assert(upstream.live_allocations() == 0);
    }
    {
        FaultAllocator upstream;
        Engine::EngineResourceGovernor governor(256);
        assert(governor.set_category_limit("test", 256));
        Engine::GovernedAllocator governed(upstream, governor, "test");
        upstream.fail_on(1, true);
        assert(governed.allocate(96) == nullptr);
        auto snapshot = governor.snapshot();
        assert(snapshot.global_used == 0);
        assert(snapshot.active_reservations == 0);
        assert(snapshot.categories.at("test").used == 0);
        assert(governed.live_allocations() == 0);
    }

    // Wrapper destructors detach live records under their mutex, then call
    // upstream deallocation after unlocking. Reentrant upstream callbacks must
    // therefore be able to query the wrapper without deadlocking.
    {
        ReentrantAllocator upstream;
        {
            Engine::TrackingAllocator tracking(upstream);
            assert(tracking.allocate(32));
            upstream.on_deallocate = [&] { (void)tracking.live_allocations(); };
        }
    }
    {
        ReentrantAllocator upstream;
        {
            Engine::BudgetAllocator budget(upstream, 128);
            assert(budget.allocate(32));
            upstream.on_deallocate = [&] { (void)budget.live_allocations(); };
        }
    }
    {
        ReentrantAllocator upstream;
        Engine::EngineResourceGovernor governor(128);
        assert(governor.set_category_limit("reentrant", 128));
        {
            Engine::GovernedAllocator governed(upstream, governor, "reentrant");
            assert(governed.allocate(32));
            upstream.on_deallocate = [&] { (void)governed.live_allocations(); };
        }
        assert(governor.snapshot().global_used == 0);
    }
    {
        ReentrantAllocator upstream;
        {
            Engine::GuardedAllocator guarded(upstream, 4096);
            void* block = guarded.allocate(32);
            assert(block);
            guarded.deallocate(block);
            upstream.on_deallocate = [&] { (void)guarded.stats(); };
        }
    }

    // Quarantine eviction, explicit draining, and limit reduction must all
    // call the injected upstream allocator after releasing GuardedAllocator's mutex.
    {
        ReentrantAllocator upstream;
        Engine::GuardedAllocator guarded(upstream, 0);
        void* block = guarded.allocate(32);
        assert(block);
        upstream.on_deallocate = [&] { (void)guarded.stats(); };
        guarded.deallocate(block);
        assert(guarded.stats().quarantined_allocations == 0);
    }
    {
        ReentrantAllocator upstream;
        Engine::GuardedAllocator guarded(upstream, 4096);
        void* block = guarded.allocate(32);
        assert(block);
        guarded.deallocate(block);
        upstream.on_deallocate = [&] { (void)guarded.stats(); };
        guarded.set_quarantine_limit(0);
        assert(guarded.stats().quarantined_allocations == 0);
    }
    {
        ReentrantAllocator upstream;
        Engine::GuardedAllocator guarded(upstream, 4096);
        void* block = guarded.allocate(32);
        assert(block);
        guarded.deallocate(block);
        upstream.on_deallocate = [&] { (void)guarded.stats(); };
        guarded.drain_quarantine();
        assert(guarded.stats().quarantined_allocations == 0);
    }

    // Pool initialization allocates metadata and backing storage separately.
    // Failure of the second allocation must roll back the first allocation.
    {
        FaultAllocator upstream;
        upstream.fail_on(2);
        bool failed = false;
        try { Engine::PoolAllocator pool(32, 8, upstream); }
        catch (const std::bad_alloc&) { failed = true; }
        assert(failed);
        assert(upstream.live_allocations() == 0);

        upstream.disable_failure();
        {
            Engine::PoolAllocator pool(32, 8, upstream);
            assert(upstream.live_allocations() == 2);
            void* block = pool.allocate(24);
            assert(block);
            pool.deallocate(block);
        }
        assert(upstream.live_allocations() == 0);
    }

    // ResourceManager creates the object before growing its slot table.
    // If that later PMR allocation fails, the object and control block must
    // both be reclaimed and the registry must remain usable.
    {
        auto memory = std::make_shared<FaultMemoryResource>();
        int constructed = 0;
        int destroyed = 0;
        {
            Engine::ResourceManager resources(4, memory);
            memory->fail_on(2);
            bool failed = false;
            try {
                (void)resources.create<CountedResource>(constructed, destroyed);
            } catch (const std::bad_alloc&) {
                failed = true;
            }
            assert(failed);
            assert(constructed == 1 && destroyed == 1);
            assert(resources.live_count() == 0);
            assert(memory->live_bytes() == 0);

            memory->disable_failure();
            auto handle = resources.create<CountedResource>(constructed, destroyed);
            assert(handle && resources.live_count() == 1);
            // Slot retirement must not allocate PMR metadata. Force the next
            // PMR allocation to fail and verify the freed slot is still reused.
            memory->fail_on(1);
            assert(resources.destroy(handle));
            assert(resources.live_count() == 0);
            memory->disable_failure();
            auto replacement = resources.create<CountedResource>(constructed, destroyed);
            assert(replacement.index == handle.index);
            assert(replacement.generation != handle.generation);
            assert(resources.destroy(replacement));
            assert(constructed == 3 && destroyed == 3);
        }
        assert(memory->live_bytes() == 0);
    }

    // A reservation remains held while a governed allocation is live, then
    // is returned exactly once on explicit free or allocator destruction.
    {
        FaultAllocator upstream;
        Engine::EngineResourceGovernor governor(256);
        assert(governor.set_category_limit("test", 256));
        {
            Engine::GovernedAllocator governed(upstream, governor, "test");
            void* first = governed.allocate(64);
            assert(first);
            assert(governor.snapshot().global_used == 64);
            governed.deallocate(first);
            governed.deallocate(first);
            assert(governor.snapshot().global_used == 0);

            void* leaked = governed.allocate(80);
            assert(leaked);
            assert(governor.snapshot().active_reservations == 1);
        }
        assert(upstream.live_allocations() == 0);
        const auto recovered = governor.snapshot();
        assert(recovered.global_used == 0);
        assert(recovered.active_reservations == 0);
    }
    return 0;
}
