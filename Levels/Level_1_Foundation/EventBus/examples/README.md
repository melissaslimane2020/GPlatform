# AsyncDispatch Example

## Purpose

`AsyncDispatch.cpp` is the focused, executable introduction to asynchronous event delivery in the GPlatform EventBus. It demonstrates the essential producer/consumer boundary:

1. A producer publishes an event without executing the subscriber callback inline.
2. EventBus accepts the event into its asynchronous dispatch path.
3. An EventBus worker invokes the matching subscriber.
4. The subscriber communicates completion through thread-safe state.
5. The owner drains and shuts down EventBus before leaving the program.

The example is intentionally small. It is a learning aid for the local, in-process asynchronous API, not a distributed transport demonstration, a durable message broker, or a benchmark.

## Location and ownership

- Source: `Levels/Level_1_Foundation/EventBus/examples/AsyncDispatch.cpp`
- This guide: `Levels/Level_1_Foundation/EventBus/examples/README.md`
- CMake target: `EventsAsyncDispatch`
- Public dependency: `GPlatform::Events`
- Owning system: Level 1 Foundation, EventBus

The example must consume the public EventBus headers and exported CMake target. It must not include private implementation headers, link implementation source files directly, or duplicate EventBus worker/queue logic.

## Scenario and event contract

The example models a background task that finishes and publishes a small notification:

- Event type: `BackgroundTaskFinished`
- Payload: the integer task identifier
- Producer: the `main` thread
- Consumer: a subscription callback owned by the example
- Completion signal: an atomic flag observed by the producer
- Shutdown policy: drain accepted asynchronous work before returning

The event is a notification that a task has finished. It is not the task itself, and the EventBus does not perform the background task. In a real application, the task executor owns the work and publishes the event when its own completion condition is met.

Keep event payloads value-oriented and self-contained. A queued event may outlive the stack frame that published it, so asynchronous publication must not depend on references, pointers, or views into producer-owned temporary storage. The sample's integer payload makes that lifetime boundary explicit.

## Expected execution sequence

```text
main thread                         EventBus worker
-----------                         --------------
construct EventBus
subscribe to BackgroundTaskFinished
publish event asynchronously
  |
  +-- accepted into queue --------> dequeue event
                                      invoke subscriber
                                      set atomic completion flag
observe completion flag <----------- callback returns
request draining shutdown
wait for queued/active work to finish
join workers and release subscription
return success
```

The callback may run concurrently with the publishing thread. The example must therefore use a synchronization primitive for every piece of state shared between those threads. An atomic completion flag is appropriate for this one-bit signal; it is not a substitute for synchronization of compound mutable state.

## API semantics that the example must teach

### `Subscribe<T>(callback)`

The returned `EventSubscription` is an ownership handle. Keep it alive for the entire period in which the callback is expected to receive events. Destroying or resetting it closes admission for that subscription; it must not be treated as a fire-and-forget registration.

The callback receives the event as a const reference. It must not retain that reference after the callback returns. If data must escape the callback, copy or move the required values into independently owned storage and synchronize access to that storage.

### `PublishAsync(event)`

A successful result with `EventStatus::AcceptedQueued` means that EventBus accepted the event into its asynchronous queue. It does **not** mean that a subscriber has already run, that any subscriber succeeded, or that an external side effect has committed.

The result is an admission result, not a delivery receipt. A caller that needs to observe completion must use a synchronized signal or the optional completion callback overload and inspect its terminal `EventResult`.

Publication can be rejected. The caller must inspect the result and handle statuses such as:

- `Stopped`: the bus is stopping or no longer accepts work.
- `QueueFull`: the configured queue cannot accept the event under its overflow policy.
- `QueueTimeout`: admission did not complete within the configured enqueue timeout.
- `ConsumerOverloaded`: matching consumer capacity is exhausted.
- `ValidationFailed` or `Rejected`: event context, schema, or routing policy did not permit publication.

Do not report an event as successfully dispatched merely because the call returned a truthy or accepted result. Preserve the distinction between accepted, delivered, failed, rejected, and cancelled work.

### Callback completion and memory visibility

The sample's callback writes the completion flag with release semantics. The producer reads it with acquire semantics. This establishes the required visibility relationship for the completion signal.

Use a predicate-based wait when adapting the sample to a condition variable or future. Always bound waits in examples and tests so a broken callback cannot hang a developer's terminal indefinitely. A timeout is a failed observation of completion, not proof that the callback was cancelled.

Callbacks should be short, bounded, and non-blocking where practical. They should not wait for work that requires the same EventBus worker pool, hold application locks while calling back into EventBus, or perform unbounded I/O. Exceptions must not escape as an uncontrolled process-level failure; EventBus records callback failure according to its delivery policy, and the example should make any failure relevant to its result observable.

## Shutdown and object lifetime

The owner is responsible for ending the EventBus lifecycle explicitly. For this example, the intended policy is graceful draining:

- Stop producing new events before shutdown.
- Call `Shutdown(true)` or a bounded `ShutdownForStatus(timeout, true)`.
- A draining shutdown closes admission and allows accepted queued work and active dispatches to finish.
- Do not destroy objects captured by callbacks until shutdown has completed.
- Keep the subscription handle and callback-owned state alive until no callback can access them.
- Treat a timeout as an incomplete shutdown. Retain the EventBus and every object used by its callbacks, then release or retry shutdown only after the blocking work has been resolved.

For applications that cannot wait indefinitely, prefer `ShutdownForStatus` and handle its explicit outcomes: `Stopped`, `TimedOut`, `ReentrantCall`, and `InvalidTimeout`. Do not detach worker threads or destroy callback dependencies after a timeout. A callback cannot be forcibly interrupted safely by ordinary C++ thread shutdown.

The example should return a non-zero process status if publication is rejected, completion is not observed before its deadline, or graceful shutdown does not complete. It should return zero only after the expected callback completion and successful shutdown have both been established.

## What this example does not promise

This example demonstrates only local asynchronous dispatch. It does not demonstrate or imply:

- durable persistence or replay after process restart;
- delivery across processes or machines;
- exactly-once delivery or exactly-once side effects;
- global ordering across concurrent producers or workers;
- cancellation of a callback that is already executing;
- a callback execution timeout;
- unlimited queue capacity or unlimited consumer throughput;
- completion merely from successful queue admission.

For durable delivery, use the EventBus durable publication and Outbox APIs with their documented persistence and idempotency boundaries. For cross-process delivery, use the distributed EventBus APIs and their security/transport contracts. Those are separate examples and operational concerns.

## Build

Examples are opt-in and are disabled by default. Configure the repository with the EventBus example option enabled:

```powershell
cmake -S . -B build -DGPLATFORM_EVENTS_BUILD_EXAMPLES=ON
cmake --build build --config Debug --target EventsAsyncDispatch
```

On a multi-configuration generator, select the desired configuration with `--config`. EventBus itself requires C++20, Threads, and OpenSSL 3 Crypto as declared by its owning CMake target. Use the repository's supported platform/toolchain and satisfy those dependencies before configuring.

Run the executable from the generated build output location for the selected generator and configuration. The exact executable path is generator-dependent; do not hard-code a Visual Studio or single-configuration output path into this guide.

## Verification expectations

The example is correct only when all of the following hold:

1. It compiles as the `EventsAsyncDispatch` target and links only through `GPlatform::Events`.
2. The subscription remains alive while the event can be dispatched.
3. The event is accepted before the producer waits for completion.
4. Shared completion state is accessed through a valid synchronization mechanism.
5. The wait has a finite deadline and reports timeout as failure.
6. The callback's event reference is not retained after callback return.
7. Graceful shutdown drains accepted work before callback dependencies are destroyed.
8. A failed publication, missing callback, timeout, or incomplete shutdown produces a non-zero exit status.
9. Repeated runs do not depend on sleeps for correctness or on scheduler timing for success.
10. The example makes no claim that queue admission is equivalent to successful delivery.

The EventBus test suite provides deeper coverage for queue admission, callback delivery, subscription lifecycle, concurrency, and shutdown. Enable the EventBus tests with `-DGPLATFORM_EVENTS_BUILD_TESTS=ON`; the module also provides a separate concurrency/stress option through `-DGPLATFORM_EVENTS_BUILD_STRESS_TESTS=ON`. Run the configured tests with:

```powershell
ctest --test-dir build --output-on-failure -R GPlatform.Events
```

The stress profile is opt-in and may take longer than the regular unit suite. Sanitizer profiles are configured independently through `GPLATFORM_EVENTS_SANITIZER`; use the ThreadSanitizer profile on a supported non-MSVC GCC/Clang toolchain when investigating data races. Sanitizer availability and platform support must be checked rather than assumed.

## Maintenance rules

When the example or EventBus public API changes, update this guide in the same change if the user-visible contract changes. In particular:

- Keep target names and CMake options synchronized with `EventBus/CMakeLists.txt` and `EventBus/examples/CMakeLists.txt`.
- Verify API names and result semantics against the public headers, not private implementation details.
- Keep local async dispatch distinct from durable and distributed delivery.
- Document any new timeout, cancellation, ordering, queue admission, or shutdown guarantee precisely.
- Never describe an implementation detail as a public guarantee unless the public API and tests establish it.

This guide describes the intended engineering contract of the example. It is not a claim that every capability listed as a production EventBus feature is exercised by this small program.
