#include <GPlatform/Events/EventBus.hpp>
#include <cassert>
#include <type_traits>

using namespace GPlatform::Events;

namespace {
struct FacadeCompatibilityEvent { int value = 0; };
}

static_assert(!std::is_copy_constructible_v<EventBus>);
static_assert(!std::is_copy_assignable_v<EventBus>);
static_assert(std::is_constructible_v<EventBus, EventBusConfig>);

int main() {
    EventBus bus;
    int observed = 0;
    auto subscription = bus.Subscribe<FacadeCompatibilityEvent>(
        [&](const FacadeCompatibilityEvent& event) { observed = event.value; });

    const auto result = bus.Publish(FacadeCompatibilityEvent{42});
    assert(result.status == EventStatus::Delivered);
    assert(result.delivered == 1);
    assert(observed == 42);

    subscription.Reset();
    bus.Shutdown();
    assert(bus.Snapshot().state == EventBusState::Stopped);
    return 0;
}
