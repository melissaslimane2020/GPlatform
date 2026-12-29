#include <GPlatform/Events/EventBus.hpp>

#include <cassert>

namespace
{
    struct RoutedEvent
    {
        int value = 0;
    };
}

int main()
{
    GPlatform::Events::EventBus bus;
    int observed = 0;
    auto subscription = bus.SubscribeRoute<RoutedEvent>(
        "runtime.plugins", "route-test-consumer",
        [&observed](const RoutedEvent& event) { observed = event.value; });

    const auto result = bus.PublishRouted("runtime.plugins", RoutedEvent{42});
    assert(result.status == GPlatform::Events::EventStatus::Delivered);
    assert(observed == 42);
    assert(subscription.ResetAndWait());
    bus.Shutdown();
}
