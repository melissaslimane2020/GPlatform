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
    int pluginObserved = 0;
    int secondPluginObserved = 0;
    int editorObserved = 0;

    auto pluginSubscription = bus.SubscribeRoute<RoutedEvent>(
        "runtime.plugins", "route-test-consumer",
        [&pluginObserved](const RoutedEvent& event) { pluginObserved = event.value; });
    auto secondPluginSubscription = bus.SubscribeRoute<RoutedEvent>(
        "runtime.plugins", "route-test-consumer-2",
        [&secondPluginObserved](const RoutedEvent& event) { secondPluginObserved = event.value * 2; });
    auto editorSubscription = bus.SubscribeRoute<RoutedEvent>(
        "runtime.editor", "route-test-editor",
        [&editorObserved](const RoutedEvent& event) { editorObserved = event.value; });

    // A routed publication must reach every subscriber on the selected channel,
    // without leaking the event to a subscriber registered on another channel.
    const auto first = bus.PublishRouted("runtime.plugins", RoutedEvent{21});
    assert(first.status == GPlatform::Events::EventStatus::Delivered);
    assert(first.delivered == 2);
    assert(pluginObserved == 21);
    assert(secondPluginObserved == 42);
    assert(editorObserved == 0);

    // Removing one route subscription must not disturb other subscribers or
    // change the routing of subsequent events.
    const bool pluginReset = pluginSubscription.ResetAndWait();
    assert(pluginReset);
    assert(!pluginSubscription.IsActive());

    const auto second = bus.PublishRouted("runtime.plugins", RoutedEvent{7});
    assert(second.status == GPlatform::Events::EventStatus::Delivered);
    assert(second.delivered == 1);
    assert(pluginObserved == 21);
    assert(secondPluginObserved == 14);
    assert(editorObserved == 0);

    const auto editor = bus.PublishRouted("runtime.editor", RoutedEvent{9});
    assert(editor.status == GPlatform::Events::EventStatus::Delivered);
    assert(editor.delivered == 1);
    assert(editorObserved == 9);

    const bool secondPluginReset = secondPluginSubscription.ResetAndWait();
    const bool editorReset = editorSubscription.ResetAndWait();
    assert(secondPluginReset);
    assert(editorReset);
    bus.Shutdown();
}
