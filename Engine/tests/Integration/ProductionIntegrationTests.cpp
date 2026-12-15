#include "Engine/Engine.hpp"

#include <atomic>
#include <cassert>
#include <cstdint>
#include <memory>

namespace {
struct TickEvent { std::uint64_t tick{}; };

class IntegratedSubsystem final : public Engine::ISubsystem {
public:
    explicit IntegratedSubsystem(Engine::EngineRuntime& runtime, std::atomic<std::uint64_t>& observed)
        : runtime_(runtime), observed_(observed) {}

    std::string_view name() const noexcept override { return "production-integration-probe"; }

    void bind_memory_manager(Engine::MemoryManager& memory) noexcept override {
        memory_ = &memory;
    }

    Engine::Result<void> initialize() override {
        if (!memory_) return Engine::Result<void>::failure(
            Engine::ErrorCode::InvalidState, "EngineRuntime did not inject MemoryManager");
        allocation_ = memory_->allocate(128);
        if (!allocation_) return Engine::Result<void>::failure(
            Engine::ErrorCode::InvalidState, "MemoryManager allocation failed");
        runtime_.events().subscribe<TickEvent>([this](const TickEvent& event) {
            observed_.store(event.tick, std::memory_order_release);
        });
        return Engine::Result<void>::success();
    }

    void update(double) override {
        runtime_.events().publish(TickEvent{runtime_.tick_count() + 1});
    }

    void shutdown() noexcept override {
        if (memory_ && allocation_) memory_->deallocate(allocation_);
        allocation_ = nullptr;
    }

private:
    Engine::EngineRuntime& runtime_;
    std::atomic<std::uint64_t>& observed_;
    Engine::MemoryManager* memory_{};
    void* allocation_{};
};
}

int main() {
    static_assert(Engine::kEngineApiVersion.major == 0);
    assert(Engine::engine_api_version_range_valid(
        {{0, 2, 0}, {0, 3, 0}}));

    Engine::EngineRuntime runtime;
    std::atomic<std::uint64_t> observed{0};
    assert(runtime.add_subsystem(std::make_unique<IntegratedSubsystem>(runtime, observed)));
    assert(runtime.initialize(2));
    assert(runtime.start());
    assert(runtime.tick());
    assert(observed.load(std::memory_order_acquire) == 1);

    auto task = runtime.workers()->submit([] { return std::uint64_t{42}; });
    assert(runtime.workers()->wait_and_help(task) == 42);

    void* memory = runtime.memory().allocate(256);
    assert(memory != nullptr);
    assert(runtime.memory().live_allocations() >= 1);
    runtime.memory().deallocate(memory);

    const auto telemetry = runtime.observability_snapshot();
    (void)telemetry;
    runtime.shutdown();
    assert(runtime.memory().live_allocations() == 0);
    return 0;
}
