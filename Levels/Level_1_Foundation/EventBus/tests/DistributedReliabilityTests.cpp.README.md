# DistributedReliabilityTests.cpp — Distributed Delivery Reliability Test Contract

> **Document type:** Normative target-state specification for the test source.
> **Owning level:** Level 1 — Foundation.
> **Owning system:** EventBus / Distributed Events.
> **Test source:** `Levels/Level_1_Foundation/EventBus/tests/DistributedReliabilityTests.cpp`.
> **Build target:** `DistributedReliabilityTests`.
> **CTest identity:** `GPlatform.Events.DistributedReliabilityTests`.
> **Production dependency:** `GPlatform::Events`.
> **Language baseline:** C++20.
>
> This document defines what the test must prove when complete. It is not a report that every scenario is currently implemented, nor evidence that a build or test run has passed.

## 1. Mission and verification boundary

`DistributedReliabilityTests.cpp` is the focused reliability-contract test for durable, retryable, duplicate-safe event delivery between distributed EventBus peers. Its purpose is to verify the failure boundaries where a distributed delivery can otherwise be lost, applied more than once, acknowledged too early, or made unrecoverable by a process restart.

The test must establish observable evidence for the following central guarantee:

**The system provides durable at-least-once delivery with stable event identity and receiver-side deduplication, within the configured retention, persistence, retry, and failure assumptions. It must never claim unconditional exactly-once delivery.**

The test must distinguish these states instead of treating them as synonyms:

1. An event is accepted into the sender's durable outbox.
2. A send attempt is scheduled and recorded.
3. A frame is encoded, protected, and handed to the transport.
4. The remote peer receives and validates the frame.
5. The receiving application completes its business processing transaction.
6. The receiver durably commits the processed identity and sequence.
7. A processing acknowledgement is produced and transported.
8. The sender validates the acknowledgement against the pending delivery.
9. The sender durably acknowledges/removes the matching outbox record.
10. The outbox record is eligible for retention compaction.

A successful local transport write proves only the local transport's documented success condition. It does not prove remote receipt, consumer execution, durable business effects, or acknowledgement. A lost acknowledgement can cause redelivery. Correctness therefore depends on stable identity, durable receiver deduplication, and idempotent or transactionally protected consumer effects.

This file is a reliability integration test, not a duplicate implementation of every component test. It should connect the public contracts and use deterministic test doubles at boundaries where real networking or operating-system process orchestration belongs to dedicated transport/process integration tests.

## 2. Ownership, dependencies, and non-goals

### 2.1 Ownership

- The EventBus system owns the production contracts and this test.
- `tests/CMakeLists.txt` declares the executable and CTest registration.
- `GPlatform::Events` is the production library under test.
- `EventOutbox` owns durable sender-side pending records, attempt metadata, acknowledgement state, and its journal.
- `PeerStateStore` owns durable peer-scoped processed identities and sent/received sequence high-water marks.
- `Distributed::Node` coordinates frame validation, security-provider calls, transport I/O, and peer-state sequence boundaries.
- `ProcessingAcknowledgement` and its codec own the acknowledgement value and binary representation.
- `DistributedOutboxSender` maps one outbox record into an envelope/frame and performs one send attempt.
- `DistributedOutboxRetryWorker` owns retry scheduling, cancellation, worker lifecycle, and terminal-attempt coordination.
- `EventDeadLetterStore` owns durable terminal quarantine and audit history.
- `EventJournal` supplies the journal persistence and recovery primitive used by the durable stores.

### 2.2 Dependency direction

All dependencies remain within Level 1 EventBus and the C++20 standard library. The test must consume the public EventBus target and public headers. It must not link private implementation object files, duplicate production source lists, introduce a second journal, or reach into Level 2–11 systems.

The test must not introduce production-only hooks, test-only behavior branches, hidden global registries, or a private retry/outbox/acknowledgement implementation to make a scenario pass.

### 2.3 Explicit non-goals

This test does not replace:

- `DistributedEventTests.cpp`: event envelope, schema, routing, and EventBus integration.
- `DistributedOutboxRetryWorkerTests.cpp`: exhaustive worker scheduling, cancellation, callback lifetime, and shutdown tests.
- `DistributedOutboxSenderTests.cpp`: exact Outbox-to-envelope/frame mapping and single-attempt sender contract.
- `DistributedTcpTransportTests.cpp`: socket framing, partial I/O, and TCP transport behavior.
- `DistributedProcessIntegrationTests.cpp`: real process boundaries and loopback process lifecycle.
- `DistributedSecurityProviderTests.cpp`: cryptographic provider, authentication, authorization, and tamper resistance.
- `EventJournalTests.cpp`, `EventOutboxTests.cpp`, `EventDeadLetterStoreTests.cpp`, and the PeerStateStore-specific tests: exhaustive storage primitive and journal behavior.

This test may exercise these components together through their public interfaces, but it must not become an unbounded second copy of their specialized suites.

## 3. Required system model

### 3.1 Sender-side durable path

```text
Producer / publication boundary
          |
          v
 EventOutbox::Append
          |
          v
 Durable pending OutboxEvent
          |
          v
 DistributedOutboxRetryWorker
          |  retry policy / due time / attempt deadline
          v
 DistributedOutboxSender
          |  envelope mapping / frame encoding
          v
 Distributed::Node
          |  peer/topic validation
          |  security provider
          |  durable outbound sequence reservation
          v
 Transport
```

### 3.2 Receiver-side processing path

```text
Transport / ingress adapter
          |
          v
 Distributed::Node::Receive
          |  peer/topic authorization
          |  frame protection verification
          |  frame integrity and sequence checks
          v
 Decode event envelope
          |
          v
 Consumer transaction
          |  business effect
          |  durable deduplication/processing commit
          v
 PeerStateStore
          |  processed event identity
          |  receive sequence (when applicable)
          v
 ProcessingAcknowledgement
```

### 3.3 Acknowledgement and sender retirement

```text
Receiver durable processing commit
          |
          v
 ProcessingAcknowledgement
          |
          v
 Encode / protect / transport ACK
          |
          v
 Sender validates full delivery correlation
          |
          v
 EventOutbox::Acknowledge(original EventId)
          |
          v
 Durable removal / acknowledgement tombstone
```

The diagram is a responsibility map. It does not authorize the test to invent a production acknowledgement service or claim that a complete ACK return path exists if no such public integration API is present. Where a production ACK handler is introduced, its correlation and state-transition contract must be tested through that public API. Until then, test the acknowledgement value/codec and the outbox acknowledgement primitive independently and clearly identify the integration boundary.

## 4. Reliability invariants

Every scenario must assert state and identity, not merely a boolean return value.

### 4.1 Stable event identity

- A logical event keeps the same non-zero `EventId` across every send attempt and retransmission.
- Its original non-zero sequence remains stable for the same logical delivery.
- Destination peer, destination topic, partition scope, consumer scope, schema version, and idempotency metadata must not be silently rewritten during retry.
- Reusing an event ID with a different sequence is a conflict, never a valid duplicate.
- A retry must not create a new logical event identity.
- Correlation and causation identifiers remain unchanged unless a documented transformation explicitly owns them.

### 4.2 Durable sender admission

- An event is not eligible for network delivery until its outbox append has committed successfully.
- A failed append must not create a send attempt or an apparently pending in-memory event.
- Re-appending the same identity follows the Outbox idempotency contract and must not create duplicate logical records.
- A process restart reconstructs pending records and their persisted retry metadata from the journal.
- Acknowledged records remain acknowledged after restart and must not reappear as pending.
- Journal failure or uncertain durability must not be reported as a confirmed durable append.

### 4.3 Receiver deduplication

The deduplication scope is the exact peer / partition / consumer tuple, together with the event identity and sequence. The test must distinguish:

| Input condition | Required decision |
|---|---|
| Unknown identity with a strictly newer sequence | New |
| Retained identity with the same sequence | Duplicate |
| Retained identity with a different sequence | Conflict |
| Unknown identity at or below the scope high-water mark | Stale |
| Invalid, zero, oversized, or otherwise inadmissible identity | Reject / Conflict according to the public API contract |

- The first accepted processing attempt may perform the business effect once.
- A duplicate delivery must not repeat the protected business effect.
- A duplicate may receive a duplicate acknowledgement only when the original processing commit is already durable.
- Deduplication state must survive reconstruction of `PeerStateStore`.
- Independent consumer identities must not suppress each other's legitimate processing.
- Different partitions or peers must not share a deduplication namespace accidentally.
- Retention expiry must be treated according to the documented high-water-mark and replay policy; expiry must not make an old sequence appear new.

### 4.4 ACK correctness

- An ACK is a processing result, not a TCP receipt, frame receipt, queue admission, or callback-start notification.
- The receiver must not emit `Processed` before the consumer's required durable commit.
- `Duplicate` means the same event identity and sequence were already durably processed in the same consumer scope.
- The ACK must carry the original event identity and sequence.
- The ACK codec must reject invalid magic, unsupported version, unknown kind, zero identity/sequence, missing required identity fields, truncated fields, invalid lengths, oversized input, and trailing bytes.
- Decode followed by encode must preserve the acknowledgement's semantic fields and canonical wire representation.
- A malformed or uncorrelated ACK must never retire an unrelated Outbox event.
- Sender-side acknowledgement must be durable and idempotent.
- Repeated identical ACK delivery must not corrupt Outbox state or cause a second business effect.
- An ACK for a different peer, partition, consumer, event ID, or sequence must not be accepted as confirmation for the pending delivery. This full-tuple rule belongs at the ACK integration/handler boundary; do not pretend that `EventOutbox::Acknowledge(EventId)` alone validates the full tuple.

### 4.5 At-least-once semantics

- A send failure leaves the event recoverable.
- A successful transport send leaves the event pending until its processing ACK is accepted and durably recorded.
- If the ACK is lost after receiver commit, the sender may retransmit the same event.
- The receiver must classify that retransmission as duplicate and avoid repeating the business effect.
- If a process crashes after the business effect but before receiver deduplication commit, the system cannot claim atomic exactly-once effects unless the consumer's effect and deduplication commit share a transaction. The test must document and exercise the supported transaction boundary rather than conceal this window.
- A transport error after a partial write is an uncertain outcome; the sender must retain the event and retry using the same identity.
- No scenario may infer remote processing from `Send == true`.

### 4.6 Sequence safety

- Outbound sequence reservation is durable before transport I/O when a `PeerStateStore` is configured.
- A failed send does not roll back a sequence reservation that may already have reached the remote endpoint.
- A retry with the same sequence is permitted only under the explicit reliable-retry frame semantics.
- A stale lower sequence is rejected.
- A repeated equal sequence without the reliable-retry flag is rejected.
- Receiver sequence progress is committed only after the application processing boundary has durably completed.
- Receiving a frame alone must not advance the durable processed receive high-water mark.
- A crash between receive and application commit must permit safe redelivery according to the protocol.
- Sequence state is scoped by exact peer/topic or peer/partition/consumer keys as defined by the owning API; test cases must not conflate these scopes.

## 5. Mandatory scenario matrix

The executable must maintain focused, independently diagnosable scenarios. Shared fixtures are acceptable, but one failure must identify the invariant and phase that failed.

| Scenario | Setup and injected failure | Required evidence |
|---|---|---|
| Durable admission | Append a uniquely identified event | Outbox contains exactly one pending logical event |
| Admission failure | Inject or arrange journal append failure | No send attempt and no false durable-success result |
| First delivery | Send a valid pending event | Original identity and sequence reach the transport unchanged |
| Pre-write failure | Transport rejects before accepting bytes | Event remains pending and recoverable |
| Partial/uncertain send | Transport reports failure after accepting a prefix or simulates uncertain completion | No outbox retirement; retry uses same identity |
| Remote commit then ACK loss | Receiver commits processing; ACK is dropped | Sender remains pending; receiver classifies retransmission as duplicate |
| Duplicate retransmission | Deliver same event identity and sequence again | Business-effect counter remains exactly one |
| Conflicting identity | Reuse event ID with a different sequence | Conflict is rejected; no ACK that could retire the original event |
| Stale sequence | Deliver an unknown identity with a non-increasing sequence | Stale/replay rejection; no state regression |
| Durable receiver restart | Commit processed state, reconstruct store, replay event | Duplicate classification survives restart |
| Durable sender restart | Persist pending event and retry metadata, reconstruct Outbox/worker | Original event is recovered with stable identity and due-time semantics |
| ACK codec round trip | Encode and decode Processed and Duplicate values | All identity fields and kind survive exactly |
| ACK corruption | Mutate magic, version, kind, lengths, truncation, and trailing bytes | Decoder rejects each invalid representation |
| ACK size boundary | Test exact configured maximum and one byte over | Boundary accepted/rejected consistently with the API |
| Wrong ACK correlation | Supply mismatched peer/partition/consumer/ID/sequence to ACK integration | Pending event is not retired |
| Repeated ACK | Apply the same valid ACK more than once | Idempotent success or documented already-acknowledged result; no state corruption |
| Retry budget exhaustion | Make every attempt fail until policy limit | Exactly one terminal path is selected; event is not silently discarded |
| Durable quarantine | Make terminal callback write to DeadLetterStore | Outbox removal occurs only after successful durable quarantine |
| Quarantine failure | Make DeadLetterStore persistence fail | Original event remains recoverable; no false terminal success |
| Dead-letter restart | Reopen the store after quarantine | Original identity, reason, payload policy, and audit outcome are retained |
| Retry cancellation | Request stop while an attempt is waiting or running | Cancellation is observed within the documented bound; pending event is retained |
| Worker stop/restart | Stop worker with pending work, reconstruct worker | No duplicate worker ownership; pending work can resume |
| Concurrent duplicate delivery | Race two attempts for the same scope and identity | At most one durable processing commit/business effect |
| Concurrent independent events | Process distinct IDs/scopes concurrently | No cross-talk, lost records, or sequence regression |
| Retention boundary | Exercise configured deduplication/outbox retention | Expiry and replay behavior match documented policy |
| Resource limits | Fill configured peer/outbox/dead-letter bounds | Admission is bounded and rejection is observable |
| Journal recovery | Exercise incomplete tail or recoverable corruption fixture | Recovery result is explicit; committed records remain consistent |

The test may use a compact subset of rows for each run only when the omitted behavior is covered by the owning specialized test. The reliability-critical paths (send failure, restart, ACK loss, duplicate delivery, terminal quarantine) must remain represented in this executable.

## 6. Deterministic test architecture

### 6.1 Test doubles

Use narrow implementations of public interfaces:

- **Failing transport:** deterministic failure before send completion, with a controlled diagnostic.
- **Capturing transport:** records exact frames and destinations for byte/identity assertions.
- **Frame transport:** supplies a predetermined inbound frame and can simulate malformed or truncated data.
- **Fault-injecting transport:** supports controlled failure after a configured byte/operation boundary where the interface permits that observation.
- **Security test provider:** explicit allow/deny behavior and frame transformation appropriate to the scenario. A permissive identity provider is test-only and must never be described as production cryptography.
- **Clock/scheduling seam:** use an injected clock only if the production API supports it; otherwise use short bounded deadlines and deterministic synchronization, not arbitrary long sleeps.
- **Journal fault injector:** use the public `EventJournal::FaultInjector` where a store exposes a legitimate injection path; do not patch production files or bypass store invariants.

Test doubles must be thread-safe when shared between worker and test threads. Their captured state must be protected by mutexes/atomics and read through stable snapshots.

### 6.2 Temporary resources

Every scenario that creates journals, backups, locks, sockets, or child processes must own a unique resource namespace.

- Use `std::filesystem::temp_directory_path()` as the base.
- Include a collision-resistant per-run token and scenario name in every path.
- Do not use fixed global names such as `gplatform-reliable-outbox-test.journal`.
- Do not delete a path unless the fixture created or exclusively owns it.
- Use RAII fixtures for files, directories, lock files, and process/socket cleanup.
- Clean up on normal return, assertion-independent error paths, and exception unwinding.
- If a failure artifact is intentionally retained, print its exact path and explain why.
- Avoid sharing one journal path between concurrently running test processes.

The fixture must not depend on the developer's working directory, username, machine layout, pre-existing files, network access, or public services.

### 6.3 Synchronization

- Use condition variables, promises/futures, latches, barriers, atomics, and explicit completion predicates.
- Every wait must have a finite deadline and a failure diagnostic.
- Do not use `sleep_for` as proof that an asynchronous operation has completed.
- If polling is unavoidable because the public API exposes only snapshots, use a short bounded poll interval, a fixed overall deadline, and report the final observed state.
- Never hold a fixture mutex while calling production code that can invoke a callback into the fixture.
- Avoid tests whose correctness depends on scheduler fairness or exact millisecond timing.

### 6.4 Isolation and repeatability

- Each scenario must be runnable alone and in any order.
- Parallel CTest execution must not create journal, port, peer identity, or process collisions.
- Reset all in-memory state between independent scenarios.
- Do not rely on another test having created or cleaned a file.
- Do not use public network endpoints; use deterministic in-memory transports or loopback resources only where the scenario specifically requires them.
- Ensure all worker threads are joined and all child processes are reaped before fixture destruction.

## 7. Concurrency and lifecycle requirements

The reliability test must exercise the most important cross-component races without replacing the dedicated stress suite.

### 7.1 Duplicate processing race

Two deliveries for the same peer/partition/consumer/event/sequence may arrive concurrently. The test must verify that the durable commit operation is the authoritative serialization point. An earlier read-only `Inspect` result is not a reservation and cannot be trusted as proof that a later commit will win.

The observable invariant is one business effect and one committed event identity. The losing path must resolve as duplicate or conflict according to the exact identity presented.

### 7.2 ACK and retry race

An ACK may arrive while a retry is becoming eligible or while a send attempt is in progress.

- Acknowledgement must prevent later attempts from being scheduled once its durable state is visible.
- A worker must not resurrect an acknowledged event from a stale pending snapshot.
- An already in-flight send may complete after ACK; this must not cause a second business effect.
- Duplicate receiver delivery remains safe.
- No lock order may deadlock the worker, Outbox, ACK integration, or callback.

### 7.3 Stop and dependency lifetime

- Worker shutdown must be bounded by the documented stop contract.
- The sender dependency and Outbox must outlive any callback that can access them.
- A callback requesting worker stop must not self-join or deadlock.
- A blocked sender must observe cancellation/deadline where its contract supports it.
- Destruction must not race with an active callback that references fixture state.
- Stop must not silently acknowledge, delete, or quarantine pending events.

### 7.4 Journal serialization

The test must verify the observable behavior of concurrent durable commits through the public store APIs. It must not assume that an `Inspect` followed by `CommitProcessed` is atomic. Journal append failures and durability-uncertain outcomes must not produce success-shaped in-memory state.

## 8. Retry, backoff, and terminal handling

The retry policy belongs to `EventRetryPolicy`; the worker applies it. This test validates the reliability outcome rather than reimplementing the policy algorithm.

- Attempts must be bounded by the configured maximum.
- Retry scheduling must use the policy's delay/backoff and jitter rules.
- Persisted retry timestamps use the documented wall-clock/Unix-millisecond domain; operation deadlines use `steady_clock`. Never compare these clock domains directly.
- Cancellation and deadlines must bound each send attempt.
- A transport success must not be interpreted as application ACK.
- A timeout after a send is an uncertain remote outcome and must preserve the event for retry.
- Exhaustion must select one explicit terminal action: durable quarantine, or a documented parked state requiring operator action.
- The Outbox record may be retired after quarantine only when the terminal callback confirms durable success.
- If quarantine fails, the event must remain recoverable and the failure must be visible in diagnostics/metrics.
- Operator redrive must preserve the original event identity and follow the Outbox reset/retry contract.
- Dead-letter replay must be audited and must not silently bypass validation, security, or idempotency.

The test must inspect both Outbox state and DeadLetterStore state after terminal transitions. A callback invocation counter alone is insufficient evidence.

## 9. Security and untrusted input

The test is not a cryptographic correctness suite, but it must ensure reliability logic cannot bypass security boundaries.

- Peer and topic identities are validated and bounded before state lookup or allocation.
- Malformed frames and ACK bytes are rejected before durable state mutation.
- Authentication and topic authorization failure must not commit peer state or acknowledge an Outbox event.
- A failed frame-integrity or protected-frame verification must not reach business processing.
- Oversized lengths must be rejected before unbounded allocation.
- Unknown protocol versions, flags, ACK kinds, truncated fields, and trailing data must fail closed.
- Error messages must not include payloads, proofs, credentials, keys, or unrestricted attacker-controlled data.
- Test-only permissive security providers must be clearly named and isolated.
- No test may use real credentials, production secrets, or external endpoints.

Transport-level TCP framing and cryptographic provider internals remain the responsibility of their dedicated tests.

## 10. Diagnostics and observability

A failed assertion must identify:

- scenario name and reliability phase;
- event ID and sequence using non-sensitive test values;
- peer/partition/consumer scope when relevant;
- expected and observed state;
- whether the failure occurred during admission, send, receive, processing commit, ACK, retry, quarantine, or recovery;
- relevant bounded error text from the public API.

The test may inspect the public snapshots/metrics exposed by Outbox, retry worker, journal, and dead-letter store. It must not assert private counter implementation details or depend on undocumented ordering of diagnostic text.

Metrics are supporting evidence, not a substitute for state assertions. At minimum, scenarios should distinguish attempted sends, successful local sends, send failures, exhausted retries, quarantines, storage failures, and durable pending/acknowledged counts where the owning API exposes them.

## 11. Build and CTest contract

The owning CMake file must declare this test only under `GPLATFORM_EVENTS_BUILD_TESTS`, using the existing EventBus test conventions.

Required target properties:

- Target name: `DistributedReliabilityTests`.
- Source: `DistributedReliabilityTests.cpp`.
- Link: `GPlatform::Events`.
- Language: C++20.
- Assertions remain active in all supported test configurations; `NDEBUG` must not silently disable checks.
- Apply the EventBus-owned sanitizer helper to this target.
- Use the compiler-specific warning options selected by the owning CMake configuration.
- Register exactly one stable CTest entry: `GPlatform.Events.DistributedReliabilityTests`.
- Do not add test-only dependencies to the production EventBus target.
- Do not add a second executable or duplicate target name for the same test.
- Do not make this test depend on the execution order of another test.

The current test CMake inventory already names `DistributedReliabilityTests` in the normal EventBus test target list. Any target rename, split, or gate change must update the CMake inventory and this contract together.

## 12. Developer workflows

Run these commands from the repository root on a supported toolchain. They configure and execute local tests only; they do not invoke GitHub Actions or any CI workflow.

### Configure and build the focused target

```powershell
cmake -S . -B build -DGPLATFORM_BUILD_TESTS=ON -DGPLATFORM_EVENTS_BUILD_TESTS=ON
cmake --build build --config Debug --target DistributedReliabilityTests
```

### Run only the reliability test

```powershell
ctest --test-dir build -C Debug -R "^GPlatform\\.Events\\.DistributedReliabilityTests$" --output-on-failure
```

### Run the distributed EventBus group

```powershell
ctest --test-dir build -C Debug -R "^GPlatform\\.Events\\.(Distributed|EventOutbox|EventDeadLetterStore|EventJournal)" --output-on-failure
```

### Sanitizer profile

Select a sanitizer supported by the active compiler/platform through the EventBus-owned `GPLATFORM_EVENTS_SANITIZER` option. Do not combine incompatible sanitizer runtimes. A sanitizer result is meaningful only when both compilation and linking use the matching runtime.

The exact configuration name depends on the generator. For a multi-configuration generator, use the same configuration for build and CTest.

## 13. Acceptance criteria

The test is complete only when the following evidence exists on the supported toolchain matrix:

1. A durable Outbox append survives reconstruction and preserves the original event identity.
2. A failed or uncertain send never retires the pending event.
3. A successful local send remains pending until a valid processing ACK is durably accepted.
4. Receiver processed identity and sequence survive restart.
5. A retransmission after ACK loss is classified as duplicate and does not repeat the protected business effect.
6. Conflicting event identity, stale sequence, and malformed ACK/frame input are rejected without advancing durable state.
7. ACK encode/decode preserves all defined fields and rejects every malformed boundary case.
8. A mismatched ACK cannot retire an unrelated pending delivery at the ACK integration boundary.
9. Retry attempts remain bounded, preserve identity, and respect cancellation/deadline behavior.
10. Retry exhaustion cannot silently discard the event.
11. Durable quarantine precedes Outbox retirement; quarantine failure preserves recoverability.
12. Dead-letter state and audit evidence survive reconstruction.
13. Concurrent duplicate deliveries result in no more than one durable processing effect for the same scope.
14. ACK/retry and worker-stop races complete without deadlock, data race, use-after-free, or event loss.
15. All temporary resources are unique, isolated, and cleaned up on every exit path.
16. The test runs independently, repeatedly, and under parallel CTest execution.
17. Assertions remain active and failures return a non-zero exit status.
18. CTest reports the stable test name and useful diagnostics.
19. No test depends on public network services, machine-specific paths, timing luck, or CI workflow execution.
20. The implementation and test evidence support at-least-once delivery with deduplication; no result is described as unconditional exactly-once delivery.

A test that merely observes `Send == true`, a non-empty Outbox, a successful ACK codec round trip, or a retry callback invocation does not satisfy this acceptance contract by itself.

## 14. Maintenance and change control

When changing this test:

1. Preserve the single responsibility: distributed delivery reliability across durable sender state, receiver deduplication, ACK semantics, retry, and terminal recovery.
2. Keep each scenario focused and name it after the invariant it protects.
3. Update this document whenever a public API, reliability guarantee, retry/ACK transition, or test boundary changes.
4. Keep protocol format/version expectations aligned with the acknowledgement, envelope, and frame contracts.
5. Keep peer-state scope and sequence semantics aligned with `PeerStateStore`.
6. Keep retry and shutdown expectations aligned with `DistributedOutboxRetryWorker` and `EventRetryPolicy`.
7. Keep Outbox and dead-letter durability expectations aligned with their owning stores and `EventJournal`.
8. Do not weaken an assertion to accommodate a production defect; fix the owning implementation or explicitly revise the contract through review.
9. Do not make the test pass by adding test-only production branches or by replacing a durable operation with an in-memory success stub.
10. Preserve portability and target-scoped sanitizer/warning policy.
11. Never turn a skipped platform capability into a reported pass.
12. Record any intentionally unsupported guarantee, such as atomicity between an external business database and the EventBus journal, as an explicit limitation.

## 15. Related source and contract documents

- `../README.md` — EventBus system responsibilities and architecture.
- `../CMakeLists.txt` — production target, module options, and sanitizer policy.
- `CMakeLists.txt` — test executable and CTest registration.
- `DistributedEventTests.cpp` / `DistributedEventTests.md` — distributed event integration.
- `DistributedOutboxRetryWorkerTests.cpp` / `DistributedOutboxRetryWorkerTests.cpp.README.md` — retry worker behavior.
- `DistributedOutboxSenderTests.cpp` / `DistributedOutboxSenderTests.cpp.README.md` — single-attempt Outbox sender.
- `DistributedProcessIntegrationTests.cpp` / `DistributedProcessIntegrationTests.cpp.README.md` — real process integration.
- `../include/GPlatform/Events/Distributed/DistributedEventAcknowledgement.hpp` and its `.md` contract — processing acknowledgement value and codec.
- `../include/GPlatform/Events/Distributed/PeerStateStore.hpp` and its `.md` contract — durable deduplication and peer sequence state.
- `../include/GPlatform/Events/Distributed/DistributedEventNode.hpp` and its `.md` contract — distributed send/receive boundary.
- `../include/GPlatform/Events/Distributed/DistributedOutboxSender.hpp` and its `.md` contract — Outbox-to-frame mapping.
- `../include/GPlatform/Events/DistributedOutboxRetryWorker.hpp` and its `.md` contract — retry, cancellation, and lifecycle.
- `../include/GPlatform/Events/EventOutbox.hpp` — durable pending event state.
- `../include/GPlatform/Events/EventDeadLetterStore.hpp` — terminal quarantine and audit.
- `../include/GPlatform/Events/EventJournal.hpp` — journal durability and recovery.
- `../DISTRIBUTED_TRANSPORT.md` and `../SECURITY.md` — deployment and security boundaries.

This specification is the target-state contract for `DistributedReliabilityTests.cpp`. It must evolve with the real public API and executable guarantees, while remaining explicit about what is implemented, what is verified, and what is still only a requirement.
