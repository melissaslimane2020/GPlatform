# Scene Runtime Synchronization

`include/GPlatform/Scene/SceneRuntimeSynchronization.hpp` is the stable public facade for scene lifecycle and incremental ECS World synchronization. Its implementation responsibilities are separated into focused headers:

- `SceneRuntimeSyncTypes.hpp`: delivery context, recovery reason, statistics, and immutable snapshot envelope.
- `SceneRuntimeSyncDispatcher.hpp`: consumer registry, owner-thread dispatch, callback isolation, and journal acknowledgement.
- `SceneRuntimeSyncRecovery.hpp`: full-versus-incremental selection and journal-gap recovery.
- `SceneRuntimeSyncDiagnostics.hpp`: detached per-consumer health and aggregate diagnostic snapshots.

## Runtime integration

`GameSessionController` owns the coordinator and integrates it with the actual fixed-step runtime scheduler:

- It registers the runtime event bridge during construction.
- When a play session starts, it registers the coordinator against that session's isolated runtime `Scene` and a monotonically increasing session generation.
- The scheduler invokes the coordinator at `INT_MAX` priority, after core gameplay and plugin systems with lower priorities.
- The coordinator publishes `RuntimeSceneSynchronizedEvent` through the same EventBus used by runtime systems. The event contains the scene ID, session generation, frame number, full-resynchronization flag, and incremental ECS journal batch.
- Stopping the session unregisters the scheduler callback before destroying the runtime scene. Starting another session establishes a new generation and triggers full resynchronization for every consumer.

Consumers can subscribe to `RuntimeSceneSynchronizedEvent` to update scene-side caches. The standalone `SceneManager` overload remains available for editor or other SceneManager-owned scheduler loops. Register additional consumers before the first scheduler update, and keep the coordinator and scene alive until its scheduler callback is unregistered.

## Versioned immutable full snapshots

A snapshot provider is installed with `SceneRuntimeSynchronization::SetSnapshotProvider`. It returns an owned, immutable type-erased payload (`std::shared_ptr<const T>`) captured from the supplied `const World&`. The dispatcher wraps that payload in `SceneRuntimeSyncSnapshot`, recording:

- Scene ID and scene generation.
- World identity (`World::GetWorldId()`).
- Scheduler frame.
- Exact journal cursor (`World::GetChangeCursor()`) represented by the payload.

The provider is called synchronously on the World-owning thread. The dispatcher samples the journal cursor before and after provider execution and rejects the snapshot if the World identity or cursor changed. A null payload, provider exception, or version-boundary violation causes no full delivery and no cursor advancement for affected consumers; a later frame retries. All full-resync consumers in one dispatch share the same immutable snapshot envelope.

The coordinator validates the observable version boundary, but cannot inspect a type-erased payload to prove that the provider copied every relevant component or metadata field. The provider must guarantee that its payload represents the exact sampled cursor and must test that guarantee. The legacy callback remains source-compatible: if no provider is configured, full synchronization continues to expose the existing `const World&` and context without an owned snapshot. That compatibility path is a synchronous read-only view, not a promise of immutable lifetime beyond the callback.

## Delivery identity, journal epoch, and sequence ranges

Every callback context carries a coordinator-local, monotonically increasing `batchId`. The ID is assigned per consumer delivery and retained while that delivery remains unacknowledged, so a callback retry after an exception receives the same ID. Once a callback succeeds, the next logical delivery receives a new ID. IDs are not globally unique across coordinator instances or process restarts.

`journalEpoch` scopes journal sequence values. It starts at 1 and advances when the coordinator observes a different World identity or a regression of that World's journal cursor. Consumers must compare sequence values only when their journal epochs match. A World replacement therefore cannot make an old sequence range appear continuous with the replacement journal.

`hasSequenceRange` indicates whether the context contains an actual incremental record range. When true, `firstSequence` and `lastSequence` are inclusive bounds taken from the first and last records in `changes.changes`; the record sequence values are ordered within the same journal epoch. When false, both bounds are zero and the represented high-water boundary is `changes.nextCursor` (or the snapshot's `JournalCursor()` for full resynchronization). Full resynchronization is not misrepresented as an empty incremental range.

## Delivery, acknowledgement, and recovery

- Each consumer owns an independent journal cursor.
- First delivery and every scene-generation change trigger full synchronization.
- Normal frames deliver only complete records returned by `World::ReadChangesSince`.
- A changed World identity, even if a caller reuses the same scene generation, forces full synchronization; the recovery reason is exposed in the context.\n- An expired/incomplete cursor forces full synchronization; the recovery reason is exposed in the context.
- A throwing consumer does not advance its cursor. The exact pending delivery retains its Batch ID when retried, and consumers should use that ID for idempotency because a callback may have partially applied work before throwing.
- A failed snapshot provider is isolated from incremental consumers. Consumers requiring full synchronization remain unacknowledged and retry on the next frame.
- The coordinator acknowledges only the prefix reached by every active consumer. With no registered consumers, it acknowledges the current journal cursor; a later consumer starts with full synchronization.
- Scheduler callbacks verify active World identity and run synchronously on the World-owning thread.

## Cancellation, deadlines, and classified failures

`RegisterConsumer(name, callback, options)` preserves the original two-argument call while allowing each consumer to receive a `SceneRuntimeSyncCancellation` token and a per-delivery timeout. Create a `SceneRuntimeSyncCancellationSource`, pass `source.Token()` in `SceneRuntimeSyncConsumerOptions::cancellation`, and call `source.Cancel()` from any thread to request cancellation. `source.Reset()` re-arms the same shared token for subsequent deliveries. Cancellation is cooperative: callbacks should poll `context.cancellation.IsCancellationRequested()` at safe points and stop their own work.

A positive `SceneRuntimeSyncConsumerOptions::timeout` creates a `steady_clock` deadline for each delivery. The callback can inspect `context.deadline.IsSet()`, `IsExpired()`, and `Remaining()`. Zero disables the deadline. Because callbacks execute synchronously on the World-owning thread, the coordinator cannot preempt a callback that ignores its token or deadline. It checks cancellation/deadline before invocation and again after return; a late or cancelled delivery is classified as failed and its journal cursor is not acknowledged. Consumers that need bounded latency must cooperate and return promptly.

`SceneRuntimeSyncConsumerFailure` lets a callback classify an explicit failure as `RetryableFailure` or `PermanentFailure` while preserving its message. Ordinary standard and non-standard exceptions are classified separately. Cancellation and deadline expiry have dedicated classifications. `Diagnostics().consumers[].lastFailureKind` and aggregate counters expose these outcomes without parsing diagnostic strings. Every non-success outcome leaves the delivery unacknowledged; permanent classification is diagnostic only: the dispatcher retains and retries the unacknowledged batch until the consumer is unregistered or its failure condition is resolved. The stable batch ID is retained across retries, so consumers should continue to make side effects idempotent.

## Diagnostics

`Stats()` reports frames, delivered batches and changes, full resynchronizations, consumer failures/retries, snapshot failures, and consumer count.

`Diagnostics()` returns a detached value snapshot containing the last scene/World/version boundary and one record per consumer: ID, name, World identity, acknowledged cursor, generation, initialization/health state, retry count, and last bounded failure message/frame. It does not invoke consumers or expose mutable dispatcher records. It is intended to be queried on the scheduler owner thread.

## Boundaries

This coordinator is the scene-to-runtime change-dispatch boundary. The current renderer consumes the active runtime scene during the host render callback, and runtime audio synchronization remains in its existing post-simulation/pre-render path. `RuntimeSceneSynchronizedEvent` is an extension point for additional scene-aware backends; it does not claim that a physics backend or a complete production renderer has been added. GPU calls must remain on the graphics-context owner thread. Cross-thread world mutations should continue to use `WorldStateSynchronization`, which commits commands on the ECS owner thread before this final synchronization stage.

## Verification status

The focused integration test covers immutable snapshot metadata/payload delivery, snapshot-provider failure and retry, independent consumer retry, generation replacement, per-consumer diagnostics, journal reclamation with no consumers, pre-dispatch cancellation and token re-arming, deadline visibility/expiry, and typed permanent plus exception-classified retryable failures. The test is registered as the opt-in `GPlatform.SceneRuntimeSynchronization` CTest target. This repository session does not provide a Windows/MSVC build environment, so no successful native build or execution of that test is claimed. The test must be run by the repository's supported Windows/MSVC validation workflow; no workflow was started manually.
