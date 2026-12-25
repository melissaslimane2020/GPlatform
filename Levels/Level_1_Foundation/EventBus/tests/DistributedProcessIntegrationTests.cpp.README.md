# DistributedProcessIntegrationTests.cpp — Engineering Contract

## 1. Purpose and normative status

This document defines the target-state engineering contract for
`tests/DistributedProcessIntegrationTests.cpp`. It specifies what this test
must prove, how its process and transport fixtures must behave, and which
failure boundaries must be observable. It is a specification, not a claim that
the current implementation already satisfies every item or that the test has
passed on every supported platform.

The test is the EventBus distributed-delivery integration boundary that crosses
an actual operating-system process boundary. Its job is to validate the
interaction of the distributed node, transport framing, durable peer state,
event identity/deduplication, processing acknowledgement, and durable sender
outbox across process termination and restart.

It must test externally observable contracts through public EventBus APIs.
It must not reimplement production persistence, protocol, retry, security, or
acknowledgement logic inside the test merely to make a scenario pass.

## 2. Ownership and architectural boundary

- **Owning subsystem:** Level 1 Foundation / EventBus.
- **Source under test:** `Levels/Level_1_Foundation/EventBus/tests/DistributedProcessIntegrationTests.cpp`.
- **Associated specification:** `DistributedProcessIntegrationTests.cpp.README.md`.
- **Build owner:** `Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt`.
- **Production dependency:** the public `GPlatform::Events` target.
- **Primary production contracts:** `Distributed::Node`, `Distributed::Transport`,
  `Distributed::PeerStateStore`, `EventOutbox`, distributed frame/envelope
  codecs, and the processing acknowledgement contract.
- **Test registration:** CTest under the stable name
  `GPlatform.Events.DistributedProcessIntegrationTests`.

The test owns only its fixtures, child-process protocol, test data, temporary
resources, and assertions. EventBus production components own their respective
runtime behavior. The test must not link private implementation source files,
depend on another test executable, or reach into private object state.

The test is an integration test, not a unit test for every individual codec or
transport branch. Focused codec, security, peer-store, TCP, and outbox tests
remain responsible for exhaustive local edge cases. This test proves that the
public pieces compose correctly across independent processes and restart
boundaries.

## 3. Required system model

The scenario must model two independent roles:

1. **Sender process:** owns the durable `EventOutbox`, creates or loads the
   pending event, sends its distributed frame, validates the receiver's
   acknowledgement, and only then acknowledges/removes the outbox item.
2. **Receiver process:** owns its own `PeerStateStore`, receives and validates
   the frame, makes the event-processing/deduplication decision, durably commits
   the processing identity and receive high-water mark, and returns a
   correlated processing acknowledgement.

The receiver's peer-state journal and sender's outbox journal must be distinct
files with distinct ownership. They must not be shared through inherited
in-memory objects, shared mutexes, or parent-side mutation. The parent may
inspect externally observable state by reopening the same durable files after
a child exits.

The test must use a real process boundary on every supported platform:
- Windows: launch a child executable process using a robustly quoted command
  line and a bounded process wait.
- POSIX: use an independent child process and verify its exit status. If the
  scenario requires a cold executable restart rather than only a forked process,
  use an exec-based child mode so inherited memory cannot accidentally satisfy
  the persistence assertion.

The platform-specific harness may differ, but the tested EventBus contract and
scenario outcomes must be equivalent.

## 4. Delivery and durability semantics

The integration test must explicitly distinguish these states:

- event appended to the sender outbox;
- frame encoded and submitted to the transport;
- receiver accepted and decoded the frame;
- receiver application processing committed durably;
- receiver acknowledgement emitted;
- sender validated the acknowledgement;
- sender outbox item durably acknowledged.

A successful transport write is not proof of successful application
processing. A receiver's in-memory observation is not proof of durable
processing. The sender must not delete or acknowledge an outbox item merely
because bytes were written or a connection was established.

The supported delivery guarantee exercised here is **at-least-once delivery
with durable receiver-side deduplication**. A crash after receiver commit but
before sender acknowledgement must permit redelivery. On redelivery, the
receiver must identify the already committed event and return a duplicate
acknowledgement without applying the business effect a second time.

The test must not claim end-to-end exactly-once execution. It can prove that
the event identity is durably committed once within the tested deduplication
scope and that duplicate delivery is recognized. Exactly-once external side
effects require a transaction boundary that includes the application effect
and the deduplication record; this test must not imply such a boundary unless
the tested consumer actually provides it.

## 5. Canonical end-to-end scenarios

### 5.1 First delivery and receiver commit

1. Create a unique test workspace and separate sender-outbox and receiver-peer
   journal paths.
2. Append one event with a stable non-zero `EventId`, sequence, destination
   peer, destination topic, payload, and any required metadata.
3. Start the receiver child with a clean peer-state journal.
4. Establish a local-only transport connection.
5. Send the event through the public distributed node/outbox sending path.
6. The receiver must decode the frame, validate its identity and sequence,
   classify it as new, and commit the processed event identity together with
   the received sequence using the durable peer-state API.
7. The receiver must terminate deliberately after durable commit but before
   the sender can observe a processing acknowledgement.
8. The parent must verify that the sender outbox still contains the event.
9. After the receiver exits, a newly created process/store instance must be
   able to reopen the receiver journal and observe the committed state.

This scenario establishes the critical crash window: receiver commit succeeded,
but the acknowledgement was lost.

### 5.2 Receiver restart and duplicate redelivery

1. Start a new receiver process using the same receiver journal path and a new
   in-memory node/store instance.
2. Redeliver the same logical event with the same identity and sequence under
   the protocol's explicitly supported retry semantics.
3. The receiver must classify it as a duplicate in the same peer/partition/
   consumer scope.
4. The receiver must not repeat the application processing effect.
5. The receiver must emit a valid `ProcessingAcknowledgement` containing the
   original event ID, sequence, receiver peer identity, partition key,
   consumer identity, and `Duplicate` acknowledgement kind.
6. The sender must decode and validate the acknowledgement, including every
   field that binds it to the pending outbox item and intended receiver.
7. Only after successful validation may the sender call
   `EventOutbox::Acknowledge`.
8. Reopening the outbox after the acknowledgement must show the event is no
   longer pending, while the receiver's durable deduplication state remains.

A malformed, truncated, oversized, stale, wrong-peer, wrong-event, wrong-
sequence, wrong-partition, wrong-consumer, or unsupported-kind acknowledgement
must never remove the pending outbox item.

### 5.3 Corrupted frame rejection

The receiver must reject a frame whose integrity-protected bytes have been
modified. The test must verify all of the following:

- the receive operation fails;
- no payload is exposed as successfully received;
- no processed-event identity is committed;
- no receive high-water mark is advanced as if processing succeeded;
- no successful processing acknowledgement is emitted;
- the child exits with a diagnostic failure code that identifies the scenario.

The test must distinguish frame-integrity rejection from a generic socket
failure. The corrupted bytes must reach the receiver's protocol validation
path; the test must not accidentally test only an early disconnect.

### 5.4 Transport loss and pending outbox preservation

When the sender cannot complete the transport operation, the event must remain
durable and pending in the outbox. The test must prove this by reopening the
outbox from a fresh object after the failed attempt.

The scenario must distinguish connection failure, partial write, peer
termination, timeout, and cancellation where the transport contract exposes
those outcomes. It must not interpret a local write-buffer acceptance as a
remote processing acknowledgement.

### 5.5 Recovery after sender restart

A sender restart must reconstruct the pending item from the durable outbox and
be able to redeliver it without creating a new logical event identity or
silently changing its payload, destination, sequence, schema version, or
idempotency metadata. The test must verify that retry metadata can evolve while
the immutable event identity remains stable.

## 6. Protocol, acknowledgement, and identity invariants

The test must verify the following invariants through public codec and runtime
interfaces:

- Frame headers and payloads obey the configured maximum frame size.
- Sequence values are non-zero and follow the supported monotonic/retry rules.
- A retry of an already-sent sequence is accepted only when the protocol retry
  flag and node contract permit it.
- A stale or out-of-order sequence is rejected.
- Event identity and transport sequence are treated as related but distinct
  concepts.
- Deduplication is scoped by peer, partition, and consumer identity.
- A duplicate event does not become a new event merely because it arrived in a
  new process.
- Acknowledgement kind is restricted to the supported values
  (`Processed` and `Duplicate`).
- Acknowledgement encoding is bounded and decoding rejects trailing bytes,
  invalid versions, invalid kinds, invalid identities, and truncated fields.
- The sender matches an acknowledgement against the exact pending event and
  expected receiver scope before mutating durable outbox state.

The test must not use a home-grown acknowledgement encoding as a substitute
for the production acknowledgement codec. Any transport envelope used to
carry acknowledgement bytes must be explicitly test-harness framing around the
production encoded acknowledgement, with length bounds and complete-read/
complete-write behavior.

## 7. Transport fixture contract

The transport fixture must exercise a real inter-process byte stream while
remaining hermetic and independent of external infrastructure.

- Use loopback TCP or a local IPC primitive appropriate to the platform.
- Never connect to a public host or depend on DNS, the Internet, or a remote
  service.
- Use ephemeral ports or collision-resistant local IPC names.
- Bind only to loopback when TCP is used.
- Implement complete reads and writes that correctly handle partial system
  calls and interruption.
- Validate every length prefix before allocating memory.
- Reject zero-length frames when the production transport contract rejects
  them, and reject lengths above the configured maximum.
- Handle orderly close, reset, peer exit, and short reads without treating
  partial data as a complete frame.
- Bound connect, send, receive, accept, and child-wait operations.
- Propagate useful error context without exposing secrets or dumping payloads.
- Close every socket on every path and ensure shutdown unblocks pending I/O.

The test fixture must not silently duplicate the production TCP framing
contract and then claim to validate `TcpTransport`. If a small adapter is
needed to connect a child process to the test scenario, document its framing
as harness-only and separately exercise the production transport in
`DistributedTcpTransportTests`.

## 8. Process lifecycle and synchronization

Child-process management is part of the test's correctness contract.

- Every child launch must be checked before any wait or I/O assumes it exists.
- Every child must have a bounded startup and completion deadline.
- The parent must detect early child exit and report its exit code.
- Every successful launch must lead to exactly one reap/handle-close path.
- Windows process and thread handles must be closed on success, timeout, and
  error paths.
- POSIX child processes must be reaped with checked `waitpid` semantics;
  interrupted waits must be retried where appropriate.
- A timed-out child must be terminated according to a documented cleanup
  policy, then reaped.
- Parent and child must use an explicit synchronization protocol rather than
  arbitrary sleeps to create crash windows.
- A child must report which phase it reached so the parent can distinguish
  startup failure, receive failure, durable-commit failure, acknowledgement
  failure, and expected crash-window completion.
- The test must not leave orphaned processes after a failed assertion or
  exception.

A child exit code is part of the test protocol. Define named constants or an
equivalent structured result for each expected outcome; avoid unexplained
numeric literals spread through the test.

## 9. Persistence isolation and filesystem hygiene

Each test invocation must own a unique temporary directory. Fixed global names
in the system temporary directory are not sufficient because parallel test
runs, multiple build trees, or multiple users may collide.

The fixture must:
- create a unique directory using an atomic filesystem operation;
- keep sender and receiver journals, backups, lock files, and diagnostic
  artifacts beneath that directory;
- ensure the receiver and sender never open the same journal path;
- verify persistence by destroying the old object/process and reopening from
  disk in a fresh object/process;
- clean up only paths created by the current test;
- clean up on both success and failure using RAII;
- avoid deleting a pre-existing file that happens to have a matching name;
- preserve a failed-run artifact only under an explicit opt-in diagnostic mode,
  and print the exact retained path when doing so.

Filesystem assertions must distinguish a missing file, an empty file, a
corrupt journal, a valid empty journal, and a valid journal containing the
expected record. A successful constructor alone is not sufficient proof that
the intended state was recovered.

## 10. Security boundary

A permissive fake `SecurityProvider` may be used only to isolate transport and
durability behavior in a clearly named non-security scenario. It must never be
presented as evidence that authentication, authorization, encryption, or
tamper resistance works.

Security-specific coverage belongs primarily to
`DistributedSecurityProviderTests` and the focused security tests. This
integration test should still verify that the distributed node invokes the
provider at the documented boundary and that a rejected authentication,
authorization, or protected-frame verification result cannot advance durable
processing state or trigger a positive acknowledgement.

Never put credentials, proofs, private keys, tokens, or sensitive payloads in
the repository, test logs, command lines, or temporary diagnostics.

## 11. Determinism, bounded execution, and failure diagnostics

The test must be deterministic and safe for routine local and CI execution.

- No unbounded blocking socket calls, process waits, or pipe reads.
- No arbitrary sleep as the sole synchronization mechanism.
- No dependence on wall-clock timing for ordering assertions.
- Use steady-clock deadlines for timeouts.
- Use unique event IDs and isolated state per invocation.
- Keep the scenario independent of test execution order.
- Make every expected failure explicit and verify the corresponding state.
- Report the scenario name, process role, phase, expected result, actual result,
  and relevant non-secret error message.
- Return non-zero on every unexpected result.
- Do not swallow exceptions or convert setup failures into a skipped success.
- Assertions must remain enabled for the target in every supported build
  configuration.

Operations with side effects must not be hidden inside `assert(...)`
expressions. Execute the operation, store its result, and then assert/check the
result. This keeps the test correct if assertion configuration changes and
ensures the operation is not accidentally omitted by a build mode.

The integration target must have an explicit CTest timeout sized for its
bounded child and transport deadlines. Its test label should identify it as an
EventBus integration/process test so it can be selected independently from
fast unit tests and stress workloads.

## 12. Platform parity

The Windows and POSIX implementations must prove the same externally visible
contract, even if their process and socket APIs differ.

| Concern | Windows | POSIX |
|---|---|---|
| Child creation | Independent executable process | Independent child process; use exec when a cold restart is required |
| Local transport | Loopback TCP or supported local IPC | Loopback TCP or supported local IPC |
| Socket lifecycle | Winsock startup, shutdown, close | socket shutdown and close |
| Process completion | Bounded wait and checked exit code | Bounded wait, checked wait status, and reap |
| Temporary data | Unique filesystem directory | Unique filesystem directory |
| Cleanup | Close process/thread handles and sockets | Reap child and close descriptors |

Platform-specific code must remain isolated behind small helpers. Do not
weaken assertions on one platform to accommodate a different fixture. A
platform that cannot provide a required process/transport capability must be
reported as unsupported or not built by an explicit capability gate, never
counted as a successful execution.

## 13. Build and CTest contract

The target must be declared in
`Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt` and must:

- build from `DistributedProcessIntegrationTests.cpp`;
- link only to `GPlatform::Events` plus platform system libraries required by
  the test harness;
- require C++20;
- inherit the EventBus test warning and sanitizer policy;
- keep assertions enabled in supported configurations;
- register exactly one stable CTest entry named
  `GPlatform.Events.DistributedProcessIntegrationTests`;
- apply a finite CTest timeout;
- carry labels that make it discoverable as an EventBus integration/process
  test;
- be gated by the same EventBus test option as its executable;
- avoid invoking workflows or external infrastructure.

The test must remain independently buildable and runnable. It must not require
other test targets to execute first or share their mutable fixtures.

## 14. Required verification matrix

The integration test should cover at least the following observable outcomes:

| Scenario | Receiver durable state | Sender outbox | Required result |
|---|---|---|---|
| First delivery, commit, ACK withheld | Event committed | Event pending | Crash window reproduced |
| Receiver restart and duplicate redelivery | Same event recognized as duplicate | Event pending until ACK validated | No second processing effect |
| Valid duplicate ACK | Deduplication retained | Event acknowledged | Pending item removed durably |
| Wrong event ID in ACK | Unchanged | Still pending | ACK rejected |
| Wrong sequence or peer in ACK | Unchanged | Still pending | ACK rejected |
| Malformed/truncated ACK | Unchanged | Still pending | Decode/validation rejected |
| Corrupted event frame | No processed commit | Still pending | Integrity failure |
| Oversized/truncated frame | No processed commit | Still pending | Bounded rejection |
| Transport disconnect before delivery | No false commit | Still pending | Retry remains possible |
| Sender restart with pending item | Receiver state unchanged | Item recovered | Same logical event redelivered |
| Receiver journal reopen | Committed identity recovered | As dictated by ACK state | Durable recovery proven |
| Isolated parallel invocation | Independent state | Independent state | No cross-test interference |

The matrix is a minimum. Add focused cases when a regression risk exists, but
keep each scenario's invariant and expected state explicit.

## 15. Non-goals

This test is not the sole verification of:

- every malformed binary frame or envelope combination;
- all TCP reconnect, keep-alive, cancellation, and socket-lifecycle cases;
- cryptographic correctness or production key management;
- scheduler fairness, retry backoff, or long-running retry-worker behavior;
- throughput, latency, or load capacity;
- distributed consensus or multi-node quorum behavior;
- atomicity of arbitrary external business side effects;
- end-to-end exactly-once processing without a transactional consumer boundary.

Those responsibilities belong to focused unit, protocol, transport, security,
retry-worker, stress, benchmark, and transactional-consumer tests. This
integration target must verify the critical cross-component process/restart
path without becoming a substitute for the rest of the suite.

## 16. Completion criteria

This test is complete only when:

1. It launches independent processes and proves that in-memory state is not
   carrying the restart scenario.
2. It proves receiver deduplication state survives process termination and
   reopens correctly.
3. It reproduces the receiver-commit/ACK-loss crash window.
4. It proves duplicate redelivery does not repeat the committed processing
   effect.
5. It validates a production-format acknowledgement against the exact pending
   event before acknowledging the sender outbox.
6. It proves malformed acknowledgements, corrupted frames, and transport
   failures cannot produce false success or data loss.
7. It uses bounded I/O and process deadlines with deterministic synchronization.
8. It isolates all temporary files and cleans up all child processes and
   operating-system resources.
9. Windows and POSIX implementations provide equivalent assertions for the
   scenarios they claim to support.
10. CMake/CTest registration is gated, discoverable, labelled, and time-bounded.
11. The test builds with the supported EventBus toolchain and passes in the
    relevant configurations.
12. The test reports enough diagnostic context to reproduce a failure without
    exposing secrets.

A green test result is meaningful only when the process restart, durable
reopen, duplicate classification, acknowledgement validation, and outbox
preservation assertions all ran. A skipped central scenario, failed child
launch, or missing platform path must never be reported as a pass.

## 17. Related contracts

The implementation and this specification must remain aligned with:

- `include/GPlatform/Events/Distributed/DistributedEventNode.hpp`
- `include/GPlatform/Events/Distributed/DistributedEventAcknowledgement.hpp`
- `include/GPlatform/Events/Distributed/PeerStateStore.hpp`
- `include/GPlatform/Events/Distributed/DistributedEventTransport.hpp`
- `include/GPlatform/Events/Distributed/DistributedEventSecurity.hpp`
- `include/GPlatform/Events/Distributed/DistributedEventProtocol.hpp`
- `include/GPlatform/Events/Distributed/DistributedOutboxSender.hpp`
- `include/GPlatform/Events/EventOutbox.hpp`
- `src/Distributed/PeerStateStore.cpp`
- `src/Distributed/TcpTransport.cpp`
- `src/EventOutbox.cpp`
- `tests/CMakeLists.txt`
- `tests/DistributedEventTests.cpp`
- `tests/DistributedReliabilityTests.cpp`
- `tests/DistributedTcpTransportTests.cpp`
- `tests/DistributedOutboxSenderTests.cpp`

These files own adjacent production or test contracts. This document owns the
cross-process integration expectations for
`DistributedProcessIntegrationTests.cpp`; it does not supersede their
individual specifications.
