# BasicPublishSubscribe.cpp — Basic EventBus Publish/Subscribe Contract

## 1. Purpose and status of this guide

This document defines the engineering and teaching standard that the `BasicPublishSubscribe.cpp` example is expected to satisfy. It is a forward-looking contract for the example, not an inventory of its current implementation and not a claim that every requirement below is already implemented.

The example is the first executable introduction to the local, in-process GPlatform EventBus API. It should teach one complete and deterministic interaction:

1. Define a small, value-oriented event type.
2. Construct an EventBus.
3. Register an explicit local route for that event type.
4. Subscribe a consumer and retain its subscription handle.
5. Publish one event with matching routing context.
6. Verify the delivery result rather than assuming success.
7. Release the subscription and shut down cleanly.

The example should remain deliberately small. Its purpose is to teach the essential publish/subscribe contract, not to demonstrate every EventBus feature.

## 2. Ownership and repository location

| Item | Contract |
|---|---|
| Owning level | Level 1 — Foundation |
| Owning system | EventBus |
| Source | `Levels/Level_1_Foundation/EventBus/examples/BasicPublishSubscribe.cpp` |
| This guide | `Levels/Level_1_Foundation/EventBus/examples/BasicPublishSubscribe.cpp.README.md` |
| CMake target | `EventsBasicPublishSubscribe` |
| Public link target | `GPlatform::Events` |
| Public umbrella header | `<GPlatform/Events/Events.hpp>` |
| Language standard | C++20 |

The example belongs to Level 1 because EventBus owns the event publication, subscription, routing, delivery-result, and subscription-lifecycle contracts. Higher levels may publish and consume domain events, but they must not create a parallel event bus or take ownership of these Foundation mechanisms.

## 3. Intended learning outcome

After reading and running the example, a developer should understand the following distinctions:

- An event is a value describing something that happened; it is not a command that transfers ownership of the publisher's objects.
- A subscription is a live resource represented by an `EventSubscription` handle.
- A route is an explicit delivery policy, not an implicit consequence of registering a callback.
- A successful call to `Publish` must be verified through its `EventResult`.
- The callback receives a borrowed, read-only event value whose reference must not escape the callback.
- The EventBus owns dispatch mechanics; the application owns the event meaning, consumer behavior, and the lifetime of objects captured by callbacks.

The example is successful only when the intended consumer actually receives the event and the program verifies that outcome.

## 4. Canonical scenario

Use a small asset-notification scenario:

- Event type: `AssetLoaded`.
- Payload: an asset path represented by an owned `std::string`.
- Publisher: the example's `main` function.
- Subscriber: a callback registered for `AssetLoaded`.
- Route channel: a stable local example channel such as `assets.loaded`.
- Expected result: one matching subscriber receives the event.

The event should contain only the information required to communicate the fact that the asset was loaded. It should not contain a raw pointer to an asset object, a reference to a local variable, a file handle with an undocumented lifetime, or a view into temporary storage.

The example must not imply that EventBus loads the asset. The asset-loading subsystem performs that work; the event only announces the completed domain fact.

## 5. Required execution flow

The example should express the following sequence in this order:

1. Define the event payload type before using it with EventBus.
2. Construct the EventBus with the default local configuration unless the example has a documented reason to override it.
3. Register the event's local channel through the public router API.
4. Configure and create the subscription.
5. Keep the returned `EventSubscription` alive while publication and callback delivery are expected.
6. Construct an `EventContext` whose channel matches the registered route.
7. Publish the event synchronously.
8. Check the exact result status and delivered count.
9. Reset the subscription and, where appropriate, wait for it to become idle.
10. Shut down the EventBus gracefully before callback dependencies or captured state are destroyed.

The sample should not use arbitrary sleeps, polling loops, detached threads, or timing assumptions. Synchronous publication is the simplest way to demonstrate the basic contract.

## 6. Routing is explicit

A newly constructed `EventRouter` does not enable the local unregistered-route fallback by default. A basic example must therefore not assume that merely subscribing to an event makes every publication routable.

For this local example, register a channel using the public API:

```cpp
bus.Router().Add(typeid(AssetLoaded), "assets.loaded");
```

Then publish with a context that uses the same channel:

```cpp
EventContext context;
context.channel = "assets.loaded";
context.source = "example.basic-publish-subscribe";
```

The route's event type and channel must match the published event and its context. If the route is missing or the context channel does not match, publication may be rejected with `EventStatus::Rejected`.

Do not enable `SetAllowUnregisteredLocal(true)` merely to make the example pass. The primary lesson should be explicit route registration. The local fallback is a deliberate policy switch and should only be shown in a separate, clearly labelled example if its behavior itself is the subject being taught.

This example is for ordinary local events. Confidential or Restricted events require the stronger schema, route-policy, and authorization controls defined by EventBus; a simple channel registration is not a substitute for those controls.

## 7. Event type and payload rules

The event type should be:

- A concrete C++ object type satisfying the public `EventType` concept.
- Small and easy to understand.
- Value-oriented, with owned payload members.
- Independent of EventBus implementation classes.
- Free of references or pointers whose lifetime is not guaranteed through delivery.

For the basic example, a structure containing one `std::string` is sufficient. The sample should not introduce custom serialization, schema registration, persistence, or version migration unless the example's learning objective changes.

A C++ event type is not automatically a durable wire contract. The default `EventSchema<T>` is a local type-level default, not a published stable event identity. If the event later crosses process boundaries, is persisted, or is consumed by independently versioned components, it needs an explicitly owned schema with a stable name, owner, version, compatibility policy, validation rules, classification, and applicable retention/consumer restrictions.

## 8. Subscription contract and callback lifetime

The public API returns an `EventSubscription` from `Subscribe<T>(callback, options)`. The sample must store that handle in a named local variable for as long as delivery is required.

The example should teach these rules:

- The callback receives the event as `const T&`; it must not retain that reference after returning.
- If callback data must outlive the callback, copy the required values into independently owned storage and synchronize access where necessary.
- Objects captured by reference must outlive every possible callback invocation.
- Do not capture a local variable by reference if its lifetime is shorter than the subscription.
- Destroying or resetting the subscription deactivates that subscription; it is not a fire-and-forget registration.
- The subscription handle is move-only and its destructor resets it.
- `ResetAndWait(timeout)` can be used when the owner must ensure that in-flight callbacks have become idle before releasing callback dependencies.

For this synchronous example, the callback should do only a small, bounded operation such as printing the asset path. It should not perform long-running I/O, wait for another EventBus callback, hold unrelated application locks, or call back into complex application services.

## 9. Publication and result verification

The example should use the synchronous public operation:

```cpp
const EventResult result = bus.Publish(event, context);
```

It must verify both:

- `result.status == EventStatus::Delivered`
- `result.delivered == 1`

The exact expected count is one because the canonical scenario registers one matching consumer. If the example intentionally changes to multiple consumers, it must update the expected count and explain the fan-out behavior.

Do not use only `if (result)` as proof that a callback ran. `EventResult::Accepted()` intentionally treats statuses such as `NoSubscribers` as accepted outcomes, while the learning objective here requires actual delivery to the expected consumer.

Relevant result states include:

| Status | Meaning for this example |
|---|---|
| `Delivered` | At least one matching callback completed successfully; verify the delivered count too. |
| `NoSubscribers` | Publication found no matching consumer; this does not satisfy the example's expected outcome. |
| `Rejected` | Routing or another policy rejected publication. |
| `ValidationFailed` | Event context or validation did not satisfy the active contract. |
| `ListenerFailed` | A subscriber callback failed. |
| `Stopped` | The EventBus no longer accepts this publication. |
| `Unauthorized` | An active access-control policy denied the operation. |

The program must return a non-zero process exit code if the expected delivery does not occur. It must not print a success message or return success merely because `Publish` returned.

## 10. Reference shape of the intended example

The following illustrates the expected level of simplicity and the public API boundaries. It is a design reference for the example, not a statement that the current source file already has this exact content.

```cpp
#include <GPlatform/Events/Events.hpp>

#include <iostream>
#include <string>
#include <typeindex>

struct AssetLoaded {
    std::string path;
};

int main() {
    using namespace GPlatform::Events;

    EventBus bus;

    bus.Router().Add(typeid(AssetLoaded), "assets.loaded");

    EventSubscriptionOptions options;
    options.channel = "assets.loaded";

    auto subscription = bus.Subscribe<AssetLoaded>(
        [](const AssetLoaded& event) {
            std::cout << "Loaded: " << event.path << '\\n';
        },
        options);

    EventContext context;
    context.channel = "assets.loaded";
    context.source = "example.basic-publish-subscribe";

    const EventResult result =
        bus.Publish(AssetLoaded{"assets/hero.glb"}, context);

    const bool delivered =
        result.status == EventStatus::Delivered &&
        result.delivered == 1;

    subscription.ResetAndWait(std::chrono::seconds(1));
    bus.Shutdown(true);

    return delivered ? 0 : 1;
}
```

If this reference shape is adopted, include the required standard header for the timeout type (for example, `<chrono>`) explicitly. Keep standard-library dependencies explicit rather than relying on transitive includes. If cleanup reports an incomplete wait or shutdown in a future variant that can run callbacks concurrently, the program must not destroy callback-owned state while work may still be using it.

## 11. Local dispatch is not asynchronous or durable delivery

This example demonstrates local synchronous publication through `Publish`. It must not claim to demonstrate:

- `PublishAsync` queue admission or asynchronous completion callbacks.
- Durable publication, an Outbox, journal persistence, or replay after restart.
- Cross-process or network transport.
- Remote acknowledgements.
- Exactly-once delivery or exactly-once external side effects.
- Global ordering among concurrent producers.
- Automatic retries or dead-letter handling.
- Schema evolution or compatibility between independently deployed producers and consumers.

These are separate EventBus contracts. Use the dedicated examples and documentation for asynchronous dispatch, advanced event configuration, durability, and distributed transport. In particular, queue admission is not a delivery receipt, durable storage is not the same as successful consumer processing, and a transport accepting a frame is not proof of remote processing.

## 12. Build integration

The example is registered by:

- `Levels/Level_1_Foundation/EventBus/CMakeLists.txt`, through the opt-in `GPLATFORM_EVENTS_BUILD_EXAMPLES` option.
- `Levels/Level_1_Foundation/EventBus/examples/CMakeLists.txt`, which defines the `EventsBasicPublishSubscribe` executable and links it to `GPlatform::Events`.

Examples are disabled by default. From the repository root, configure and build the target with:

```powershell
cmake -S . -B build -DGPLATFORM_EVENTS_BUILD_EXAMPLES=ON
cmake --build build --config Debug --target EventsBasicPublishSubscribe
```

For a single-configuration generator, select the desired build type at configure time (for example, `-DCMAKE_BUILD_TYPE=Debug`) and omit `--config` from the build command. The executable output directory is generator- and configuration-dependent; do not document a single hard-coded binary path as universal.

The EventBus production target requires C++20, Threads, and OpenSSL 3 Crypto as declared by its owning CMake configuration. Consumers should link through `GPlatform::Events`; the example must not compile EventBus implementation files directly or reach into private source directories.

## 13. Verification expectations

A correct implementation of this example should satisfy all of the following:

1. The `EventsBasicPublishSubscribe` target configures, compiles, and links through `GPlatform::Events`.
2. The event type owns its payload and contains no borrowed temporary storage.
3. The route is explicitly registered for the event type.
4. The publication context uses the registered route channel.
5. The subscription is retained while delivery is expected.
6. The callback uses the event only during its invocation.
7. The expected callback is actually invoked exactly once.
8. The returned result is checked for `Delivered` and the expected delivered count.
9. A route rejection, missing subscriber, callback failure, or other unexpected result produces a non-zero exit code.
10. Cleanup deactivates the subscription and shuts down the EventBus in a defined order.
11. The example does not depend on sleeps, race-prone polling, external services, network access, or durable storage.
12. Its output and exit status are deterministic and useful to a developer running it locally.

The EventBus test suite provides deeper coverage than this example should attempt to reproduce. Relevant coverage includes:

- `EventCoreTests`: synchronous delivery, validation, asynchronous completion, and consumer admission behavior.
- `EventRoutingContractTests`: explicit routing and scoped route contracts.
- `EventSubscriptionLifecycleTests`: subscription reset, waiting, pause/resume, and callback lifecycle behavior.
- `EventConcurrencyTests`: concurrency and lifecycle stress coverage.

The test targets are registered under the `GPlatform.Events.*` CTest namespace when `GPLATFORM_EVENTS_BUILD_TESTS` is enabled. The basic example is not a replacement for those tests, and passing this executable does not establish the correctness of every EventBus feature.

## 14. Architectural and security boundaries

The example must preserve these ownership rules:

- EventBus owns dispatch infrastructure, route evaluation, subscription registration, and result reporting.
- The event's domain owns the meaning and evolution of its payload.
- The publisher owns the decision that a domain fact should be announced.
- The subscriber owns its reaction and any external side effects.
- The application host owns the trusted identity and authorization context when access control is enabled.
- Durable stores and distributed transport are opt-in capabilities with separate contracts and operational ownership.

A channel name, source string, tenant ID, workspace ID, or project ID is routing/context metadata. None of these values, by itself, proves the identity or authority of a producer or consumer. Do not present the basic local example as a security boundary or as a production authorization pattern.

Do not place secrets, credentials, private user data, or production payloads in the sample. Keep diagnostic output limited to the non-sensitive asset path used by the example.

## 15. Maintenance requirements

Whenever the source example, public EventBus API, route behavior, CMake target, or result semantics change, review this guide in the same change.

In particular:

- Keep the target name synchronized with `examples/CMakeLists.txt`.
- Verify every API name and behavior against public headers and the tests.
- Keep the explicit route and matching context visible in the teaching flow.
- Preserve the distinction between accepted publication and actual delivery.
- Preserve the distinction between local synchronous dispatch, asynchronous dispatch, durable delivery, and distributed transport.
- Update the expected result and exit-code contract if the scenario changes.
- Do not turn this beginner example into a catalogue of advanced features; link to the owning documentation instead.
- Do not describe implementation details as public guarantees unless the public API and tests establish them.

## 16. Definition of done

The example and this guide are complete when a new developer can build and run the sample, understand why the route is registered, see the subscriber receive the published value, understand the returned delivery result, and identify which responsibilities belong to EventBus versus the application.

The sample should be the smallest reliable demonstration of the complete local publish/subscribe lifecycle: explicit route, retained subscription, owned event value, verified delivery, and orderly cleanup.
