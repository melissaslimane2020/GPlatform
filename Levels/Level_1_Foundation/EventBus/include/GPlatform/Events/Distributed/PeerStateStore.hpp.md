# PeerStateStore.hpp

## 1. Purpose

`PeerStateStore` is the durable, bounded state authority used by the distributed EventBus node to remember peer-scoped delivery progress across process restarts.

It persists three related forms of state:

1. **Processed-event identity state**: whether a particular event identity has already been durably processed within a peer / partition / consumer scope, and the sequence associated with that identity.
2. **Outbound sequence state**: the highest sequence reserved for sending to a peer on a topic.
3. **Inbound sequence state**: the highest received sequence that the application has explicitly committed as durably processed for a peer on a topic.

The class is deliberately a persistence and replay-protection component. It is not a transport, event dispatcher, authentication provider, event payload store, consumer transaction manager, or peer credential store.

The public contract is defined by:

- `include/GPlatform/Events/Distributed/PeerStateStore.hpp`
- `src/Distributed/PeerStateStore.cpp`

The implementation is backed by `GPlatform::Events::EventJournal`. The distributed node integration is defined by `DistributedEventNode.hpp`. The design must remain consistent with `DISTRIBUTED_TRANSPORT.md` and the EventBus distributed security contract.

## 2. Architectural ownership

### 2.1 Owning subsystem

This component belongs to **Level 1 Foundation / EventBus / Distributed Events**. It provides a low-level durable primitive to the distributed node and must not acquire dependencies on higher-level project, scene, editor, gameplay, or application systems.

### 2.2 Responsibility boundary

`PeerStateStore` owns:

- durable peer/topic outbound high-water marks;
- durable peer/topic inbound high-water marks;
- processed event-ID deduplication windows per peer/partition/consumer;
- monotonic sequence validation for each processed scope;
- bounded retention accounting and admission checks;
- journal replay and state reconstruction;
- peer-state administrative deletion;
- journal compaction, backup, and restoration;
- read-only retention and journal-storage metrics.

It does **not** own:

- network sockets, TCP listeners, retries, acknowledgements, or framing;
- peer authentication, proof generation, authorization, encryption, or key rotation;
- event payloads or business side effects;
- the transaction that makes an application handler's side effects durable;
- global event-ID generation;
- topic subscription or consumer lifecycle;
- distributed consensus or cross-node coordination.

Authentication and authorization must be completed by the configured `SecurityProvider` before data is accepted. The caller must commit received progress only after the corresponding application processing transaction has durably committed.

## 3. Public API contract

### 3.1 Construction and lifetime

```cpp
explicit PeerStateStore(std::filesystem::path journalPath);
```

Construction opens the journal and reconstructs all in-memory indexes by replaying its records. Construction must fail with an exception if the durable state cannot be recovered consistently. It must never silently start with empty state when an existing journal is corrupt or cannot be read.

The store is non-copyable. Its journal owns the underlying process-level journal lock for the lifetime of the journal object. A second process or store instance must not independently mutate the same journal file unless the journal's locking contract explicitly permits it.

The caller owns the store lifetime. Distributed nodes should share the intended store instance through shared ownership rather than opening competing stores for the same journal path.

### 3.2 Event inspection

```cpp
PeerEventDecision Inspect(
    const std::string& peer,
    const std::string& partition,
    const std::string& consumer,
    EventId eventId,
    std::uint64_t sequence) const;
```

This is a read-only classification operation. It must not append to the journal or mutate retention state.

| Decision | Meaning |
|---|---|
| `New` | The identity is not in the retained deduplication window and the sequence is newer than the scope high-water mark. |
| `Duplicate` | The same event identity is retained with exactly the same sequence. |
| `Stale` | The identity is not retained and the sequence is not newer than the scope high-water mark. |
| `Conflict` | The input is invalid, or a retained event identity is being presented with a different sequence. |

An event ID reused with a different sequence is a conflict, not a duplicate. An event with an expired identity but a sequence at or below the high-water mark is stale, not new.

The decision is a point-in-time observation. Callers must not treat `Inspect` followed by a later commit as an atomic reservation. The commit operation is authoritative and must revalidate all invariants while holding the store lock.

### 3.3 Commit processed event

```cpp
bool CommitProcessed(
    const std::string& peer,
    const std::string& partition,
    const std::string& consumer,
    EventId eventId,
    std::uint64_t sequence);
```

This operation durably records that the event was processed for the specified peer / partition / consumer scope.

A successful commit means:

- the journal append reached the journal's committed durability state;
- the event identity is represented in the retained deduplication window;
- the scope high-water mark is advanced to the committed sequence;
- subsequent inspection can classify the same retained identity and sequence as a duplicate;
- the state can be reconstructed after restart.

The sequence must be strictly greater than the scope's previous high-water mark unless the exact event identity and sequence are already retained, in which case the operation is idempotently successful. A conflicting reuse of an identity must fail.

This API must only be called after the consumer's business processing has been durably committed. It cannot make arbitrary application side effects atomic with the EventBus journal.

### 3.4 Commit processed event and received transport sequence

```cpp
bool CommitProcessedAndReceived(
    const std::string& peer,
    const std::string& partition,
    const std::string& consumer,
    const std::string& topic,
    EventId eventId,
    std::uint64_t sequence);
```

This is the preferred receive-side commit when the consumer's deduplication identity and the transport receive sequence refer to the same accepted frame.

It records processed-event identity and peer/topic receive progress in one journal record. The two state changes must be all-or-nothing from the perspective of journal replay: after a successful append and restart, both indexes advance; after a failed append, neither in-memory index may claim the commit succeeded.

If the event identity is already retained with the same sequence, the method may complete a missing receive high-water update as a recovery/idempotency path. It must reject identity conflicts, stale scope sequences, and receive-sequence regressions.

### 3.5 Read processed high-water mark

```cpp
std::uint64_t LastSequence(
    const std::string& peer,
    const std::string& partition,
    const std::string& consumer) const;
```

Returns the durable processed high-water mark for one exact scope, or zero when no committed state exists. It is not a transport-wide sequence and must not be conflated with `LastReceivedSequence`.

### 3.6 Outbound sequence state

```cpp
std::uint64_t LastSentSequence(
    const std::string& peer,
    const std::string& topic) const;

bool CommitSent(
    const std::string& peer,
    const std::string& topic,
    std::uint64_t sequence);
```

The outbound high-water mark is keyed by the exact peer/topic pair. It reserves a sequence durably before the transport write is attempted. This ordering prevents a process restart from reusing a sequence that may already have reached the remote endpoint.

A successful reservation does not prove that the network delivered the frame. A failed or interrupted send may leave a reserved sequence that must be handled by the distributed protocol's explicit retry rules. The store must not roll the reservation backward merely because the transport reports failure.

A repeated commit of the current sequence is idempotent. A lower sequence is rejected. A higher sequence advances the high-water mark only after a committed journal append.

### 3.7 Inbound sequence state

```cpp
std::uint64_t LastReceivedSequence(
    const std::string& peer,
    const std::string& topic) const;

bool CommitReceived(
    const std::string& peer,
    const std::string& topic,
    std::uint64_t sequence);
```

This is the durable application-commit high-water mark, not merely the last frame observed on a socket.

The distributed node may validate and expose a frame before the application has durably processed it. The caller must therefore invoke `CommitReceived` only after the associated processing transaction has committed. Until then, a restart may legitimately redeliver the frame under the at-least-once delivery model.

The method must reject sequence regressions. Repeating the current sequence is idempotent. A topic may be empty only where the wire/journal compatibility contract explicitly defines the empty topic as a valid legacy or default scope; new application-facing calls should use a non-empty topic.

### 3.8 Peer administration

```cpp
bool ForgetPeer(const std::string& peer);
bool ContainsPeer(const std::string& peer) const;
std::size_t PeerCount() const;
```

`ForgetPeer` durably removes all processed scopes and sent/received topic state belonging to the exact peer identity. It must append the forget marker before mutating in-memory indexes. If the append is not committed, the visible state must remain unchanged.

Forgetting a peer is a security-sensitive administrative action. It is safe only after the peer's credential/session has been revoked or otherwise made unusable. It must not be exposed as an unauthenticated remote operation. Forgetting state removes replay history; it does not revoke credentials itself.

`ContainsPeer` and `PeerCount` describe peers represented by at least one retained scope or high-water mark. They do not represent authenticated, connected, online, or currently authorized peers.

### 3.9 Retention and storage metrics

```cpp
struct PeerStateRetentionMetrics {
    std::size_t processedScopes;
    std::size_t topics;
    std::size_t eventIdentities;
    std::size_t retainedBytes;
};

PeerStateRetentionMetrics RetentionMetrics(const std::string& peer) const;
JournalStorageMetrics StorageMetrics() const noexcept;
```

Retention metrics are an operational estimate of the in-memory logical state attributed to one peer. They are not an exact allocator/RSS measurement and must not be presented as physical heap usage.

Journal storage metrics describe the backing journal file, not the logical bytes retained for one peer. Monitoring should distinguish these two measurements.

## 4. State model and key spaces

The store maintains independent key spaces:

| State | Key | Value |
|---|---|---|
| Processed event identities | `(peer, partition, consumer)` then `eventId` | sequence associated with that identity |
| Processed scope high-water mark | `(peer, partition, consumer)` | greatest committed processed sequence |
| Sent high-water mark | `(peer, topic)` | greatest durably reserved outbound sequence |
| Received high-water mark | `(peer, topic)` | greatest durably committed inbound sequence |

The partition and consumer dimensions are part of deduplication identity. They must not be collapsed into a single peer-wide event-ID set: independent consumers or partitions may legitimately process distinct ordered streams.

The topic dimension is part of transport sequence state. A high sequence on one topic must not make a lower sequence on another topic stale.

All peer, partition, consumer, and topic strings are opaque identifiers. The store must compare them exactly and must not normalize case, Unicode, separators, or whitespace implicitly. Any canonicalization belongs to the identity-producing layer and must be consistent for the lifetime of the persisted data.

## 5. Core invariants

The implementation and every future format migration must preserve these invariants:

1. **Durability before success**: a mutating method returns success only after the journal reports `Committed`.
2. **No optimistic mutation**: in-memory maps are changed only after the corresponding append is committed.
3. **Monotonicity**: processed, sent, and received high-water marks never decrease during ordinary operation.
4. **Exact deduplication**: an event identity maps to one sequence within its scope while that identity remains retained.
5. **Conflict detection**: the same retained event ID paired with a different sequence is rejected.
6. **Bounded memory**: untrusted peer-controlled keys and event identities cannot cause unbounded retained state.
7. **Restart equivalence**: replaying a valid journal reconstructs the same logical state as the successful sequence of mutations that produced it.
8. **Atomic combined receive commit**: processed identity and receive high-water mark are represented by one atomic journal record.
9. **Peer isolation**: forgetting one peer cannot delete or alter another peer's state.
10. **Scope isolation**: one partition, consumer, or topic cannot advance another independent key space.
11. **No false delivery guarantee**: a sent reservation is not proof of delivery; an observed receive sequence is not proof of application processing.
12. **Fail closed on invalid recovery**: malformed, inconsistent, or unsupported journal records prevent successful construction/recovery.

## 6. Bounded retention and admission control

The implementation must enforce hard, documented upper bounds before appending new state. The limits are part of the persistence and resource-exhaustion contract, not merely tuning hints.

The public constants currently define:

| Limit | Value | Meaning |
|---|---:|---|
| `MaxIdentityBytes` | 4,096 bytes | Maximum encoded size of each identity string |
| `MaxRememberedEventsPerScope` | 4,096 | Maximum retained event identities per processed scope |
| `MaxScopesPerPeer` | 256 | Maximum processed scopes for one peer |
| `MaxTopicsPerPeer` | 256 | Maximum distinct sent/received topics for one peer |
| `MaxRetainedBytesPerPeer` | 4 MiB | Maximum estimated logical retained state for one peer |
| `MaxPeers` | 1,024 | Maximum distinct peers represented in retained state |

Admission checks must account for the combined state of processed scopes, sent topics, and received topics. A peer cannot evade a per-peer budget by distributing state across different API families.

The event identity window retains the newest identities by their associated processing sequence. When the window is full, adding a newer committed identity evicts the oldest retained identity. The scope high-water mark remains durable after eviction, so an evicted old event is classified as stale rather than accepted as new.

A rejected admission must not append a record or partially mutate the indexes. Quota calculations must avoid integer overflow and must be applied consistently both during normal mutation and journal replay. Replay must reject a journal whose logical state violates the same safety limits.

Limits should only be changed with explicit compatibility and capacity analysis. Increasing a limit can make old journals replay differently or permit more disk growth; decreasing one can make previously valid journals unrecoverable unless a migration/compaction policy is provided.

## 7. Journal persistence format

The store uses `EventJournal` and typed records. The journal owns record framing, checksums/recovery behavior, append durability, process locking, backup, restore, and rewrite mechanics. `PeerStateStore` owns the semantic validation and reconstruction of its records.

The logical record types are:

| Record type | Logical payload |
|---|---|
| `PeerProcessed` | peer, partition, consumer, event ID, processed sequence |
| `PeerProcessedReceived` | peer, partition, consumer, topic, event ID, sequence |
| `PeerHighWatermark` | peer, partition, consumer, processed high-water mark |
| `PeerSent` | peer, topic, outbound sequence |
| `PeerReceived` | peer, topic, inbound committed sequence |
| `PeerForgotten` | peer identity whose retained state must be removed |

The current payload encoding is little-endian for fixed-width integers. Strings are length-prefixed with a 16-bit byte count and are bounded by `MaxIdentityBytes`. Event IDs and sequences are encoded as unsigned 64-bit values. Empty partition values are explicitly supported by the persisted compatibility format; empty peer and consumer identities are invalid. Empty topic handling must remain explicit and must not be broadened accidentally.

Every decoder must:

- validate each length before reading or allocating;
- reject truncated fields and trailing bytes;
- reject zero event IDs and zero sequences where the record requires positive values;
- reject invalid identity lengths and forbidden empty values;
- reject unknown record types rather than silently skipping them;
- reject impossible monotonic transitions;
- reject state that exceeds configured retention limits.

The journal format is persistent data. Any incompatible encoding change requires a versioned migration strategy, backward-compatibility tests, and a safe recovery path. Do not silently reinterpret existing records.

## 8. Recovery and reconstruction

Construction replays the journal in order and rebuilds all indexes. Replay is a deterministic state machine: a record is accepted only if its payload is valid and its transition is legal relative to all preceding accepted records.

A `PeerForgotten` record removes every key-space entry for that peer at that point in the replay history. Later records may establish new state for the same peer identity, for example after re-enrollment with a new credential lifecycle.

A `PeerProcessedReceived` record advances the processed scope and the peer/topic receive high-water mark together. The replay path must enforce the same monotonic and quota rules as the live commit path.

A `PeerHighWatermark` record exists to preserve a processed scope's high-water mark during compaction even when older event identities have been evicted from the bounded deduplication window. It must refer to a scope already established by processed identity records and must not move that scope backward.

If replay fails, the store must report recovery failure to its caller. It must not expose partially reconstructed state as a valid store.

## 9. Concurrency and process safety

All public reads and mutations must be safe to call concurrently on the same object. A store-level mutex protects the compound in-memory state and ensures that the check / append / update sequence is serialized.

The lock must cover the entire logical mutation, including:

1. input and existing-state validation that depends on the current maps;
2. retention and quota admission;
3. journal append;
4. in-memory index update after a committed append.

Do not release the lock between validation and append: doing so would permit concurrent callers to commit conflicting or out-of-order state.

Read methods must take a consistent snapshot under the same synchronization discipline. They must not return references, iterators, or views into mutable internal containers.

The journal's process lock prevents independent processes from concurrently owning the same journal. This is not a distributed lock and does not coordinate different journal paths or different machines. The class must not claim multi-writer distributed consistency.

No callback into application code should run while the store mutex is held. This component performs bounded local persistence work only.

## 10. Compaction, backup, and restoration

### 10.1 Compact

```cpp
bool Compact(const std::filesystem::path& backupPath, std::string& error);
```

Compaction must:

1. acquire the store lock;
2. create a recoverable backup of the current journal before rewriting it;
3. serialize the retained processed identities in deterministic sequence order;
4. preserve every processed scope high-water mark, including marks whose older event identities have expired;
5. preserve every sent and received high-water mark;
6. rewrite the journal as a semantically equivalent snapshot;
7. return success only if the rewrite completes successfully.

The compacted journal must reconstruct the same logical state as the pre-compaction journal. Compaction may reduce historical record volume but must not reset replay protection or delivery progress.

The backup path must be validated by the journal layer and must not alias the active journal in a way that can destroy the only recoverable copy. Callers should use a controlled directory with appropriate filesystem permissions.

### 10.2 Restore backup

```cpp
bool RestoreBackup(const std::filesystem::path& backupPath, std::string& error);
```

Restoration replaces the active journal from the designated backup and reconstructs the in-memory indexes from the restored journal. The operation must not report success if the restored journal cannot be replayed consistently.

The restore workflow must leave a clear error when either the filesystem restore or semantic replay fails. Operational tooling should retain the pre-restore journal separately when incident response or forensic retention requires it.

Backup and restore are administrative maintenance operations. They must not be triggered by untrusted peers or ordinary event handlers.

## 11. Failure semantics

| Failure | Required behavior |
|---|---|
| Invalid identity, event ID, or sequence | Reject without journal append or state mutation |
| Identity exceeds byte limit | Reject before encoding or allocation beyond bounded validation |
| Per-peer or global quota exceeded | Reject without partial mutation |
| Journal append is `NotCommitted` | Return failure and leave in-memory state unchanged |
| Journal append is `DurabilityUncertain` | Do not claim success; treat the store as requiring explicit recovery/health handling before further writes |
| Journal replay fails | Fail construction/recovery; do not continue with partial state |
| Backup creation fails | Do not rewrite the active journal |
| Rewrite fails | Return failure and preserve the journal layer's recovery guarantees |
| Restore fails or restored replay is invalid | Return failure and surface the error; do not claim restored state is healthy |

The `DurabilityUncertain` case is especially important. The caller must not blindly retry a non-idempotent higher-level action under the assumption that the record definitely was not written. The journal's documented recovery report and the store's reconstruction path are the authority for determining the state after an uncertain durability result.

The store should expose enough diagnostics through its error and journal reporting surfaces for operators to distinguish invalid input, capacity exhaustion, persistence failure, and recovery failure. It must not leak secrets or event payload contents in diagnostics.

## 12. Security and privacy requirements

Peer identifiers and topic strings may originate from remote protocol metadata. Treat them as untrusted input until the distributed node has authenticated the peer and authorized the topic.

The store must:

- enforce byte bounds before encoding;
- reject empty or invalid required identities;
- avoid unbounded allocations and unbounded map growth;
- never interpret peer strings as filesystem paths;
- never construct journal or backup paths from peer-controlled values;
- never log authentication proofs, cryptographic keys, decrypted payloads, or credentials;
- require a trusted administrative boundary for `ForgetPeer`, compaction, and restoration;
- preserve replay-protection state across restart and compaction;
- avoid treating a peer identity as proof of authentication.

The journal contains peer identities, topic names, event IDs, and sequence metadata. Deployments must protect the journal and its backups with filesystem permissions and retention policies appropriate to their metadata sensitivity. Encryption at rest, if required, belongs to the configured storage/security architecture and must not be implied by this class.

## 13. Distributed node integration

The intended receive lifecycle is:

```text
Transport receives bounded frame
        |
SecurityProvider authenticates, authorizes, and protects/unprotects
        |
Protocol validates frame structure and integrity
        |
PeerStateStore / Node checks sequence and duplicate state
        |
Application processes the event transactionally
        |
Application durably commits its side effects
        |
Node commits processed identity + received sequence
        |
Acknowledgement may be emitted by the surrounding protocol
```

The store cannot independently verify that the application transaction committed. This is a caller obligation and must be made explicit in API documentation and tests.

For outbound delivery, the intended ordering is:

```text
Validate peer/topic and outbound frame
        |
Protect frame
        |
Durably reserve outbound sequence with CommitSent
        |
Attempt transport send
        |
Retry only under the protocol's explicit same-sequence retry rules
```

A committed outbound reservation remains consumed even if the transport fails. Reusing the same sequence for a retry must be governed by the distributed protocol and authenticated retry marker, not by rolling back the store.

## 14. Testing requirements

Tests must exercise the public contract, journal behavior, recovery, resource limits, and the integration boundary. At minimum, the suite should cover:

### 14.1 Classification and monotonicity

- new event is classified as `New`;
- exact retained identity/sequence is `Duplicate`;
- same identity with a different sequence is `Conflict`;
- unknown identity at or below the high-water mark is `Stale`;
- lower and zero sequences are rejected;
- exact duplicate commit is idempotent;
- a newer sequence advances the scope high-water mark;
- independent partitions and consumers do not contaminate each other.

### 14.2 Transport sequence state

- sent and received values are isolated by peer and topic;
- a high sequence on topic A does not block a lower sequence on topic B;
- sent reservation is durable before a send attempt;
- received sequence advances only after explicit application commit;
- lower sequences are rejected and exact current values are idempotent;
- empty-topic compatibility behavior is tested separately from normal public use.

### 14.3 Combined commit

- processed identity and received sequence are written by one record;
- restart reconstructs both sides of a combined commit;
- failed append does not advance either in-memory index;
- duplicate recovery can complete a missing receive watermark only under the documented identity/sequence match;
- conflicting identity or regressing topic sequence is rejected.

### 14.4 Retention and adversarial inputs

- each identity field at the maximum byte length is accepted where valid;
- one byte over the limit is rejected;
- event identity retention evicts the oldest sequence;
- the high-water mark survives event identity eviction and restart;
- scope, topic, peer, and byte budgets are enforced;
- mixed processed/sent/received state cannot exceed a peer's combined byte budget;
- global peer count is bounded;
- quota rejection leaves the journal and maps unchanged;
- replay rejects malformed records and quota-violating state.

### 14.5 Durability and maintenance

- reconstruct state after process restart;
- recover after incomplete journal tail according to EventJournal's recovery contract;
- compact and compare all logical indexes before and after;
- preserve high-water marks when old dedup identities have been evicted;
- restore a valid backup and reconstruct equivalent state;
- reject invalid or incompatible backup data;
- verify backup/rewrite failure behavior;
- verify peer forgetting is durable and isolated to the selected peer.

### 14.6 Concurrency and process isolation

- concurrent commits to one scope produce a single legal monotonic order;
- concurrent commits to independent scopes remain correct;
- concurrent reads observe consistent values;
- concurrent quota pressure never exceeds configured bounds;
- a second process cannot open the same journal for conflicting ownership;
- run ThreadSanitizer where supported.

Tests should use isolated temporary journal and backup paths and remove all generated artifacts. Assertions must verify durable state after constructing a fresh store, not only the in-memory state of the original instance.

## 15. Build and integration

The implementation is compiled as part of the Level 1 EventBus target:

- target: `GPlatformLevel1EventBus`
- public aliases: `GPlatform::Level1::EventBus`, `GPlatformEvents`, and `GPlatform::Events`
- language level: C++20
- implementation source: `src/Distributed/PeerStateStore.cpp`
- public header installation: the EventBus include tree is installed by the module CMake configuration.

The store depends on the EventJournal implementation in the same EventBus module. It must not introduce a second journal format or a competing persistence dependency.

Relevant validation targets are the EventBus distributed tests, reliability tests, and process integration tests. Test, stress, sanitizer, fuzzing, and benchmark options are controlled by the EventBus CMake options; production builds must not accidentally enable optional analysis targets.

## 16. Operational guidance

- Place the journal in a dedicated application data directory with restricted permissions.
- Keep the active journal and backups on a filesystem whose durability and atomic replacement behavior satisfy the EventJournal contract.
- Monitor journal file bytes separately from per-peer retained-state estimates.
- Alert on repeated persistence failures, recovery failures, quota rejections, and unexpected peer-count growth.
- Schedule compaction under an explicit maintenance policy and retain backups according to incident-recovery requirements.
- Revoke peer credentials/sessions before forgetting peer state.
- Do not delete or truncate the journal manually while a process owns it.
- Do not share one journal path between unrelated environments, test processes, or application instances.
- Document the operational owner for backup retention, restore approval, and peer retirement.

## 17. Compatibility and evolution

The following are compatibility-sensitive:

- public method signatures and the meaning of each decision enum;
- key composition and the distinction between processed scope and transport topic;
- record names, field order, integer widths, endianness, and string encoding;
- empty partition/topic compatibility behavior;
- retention limits and eviction order;
- monotonicity and idempotency rules;
- compaction snapshot ordering and high-watermark preservation;
- peer-forget replay semantics.

Changes to any of these require tests against existing journal fixtures and a documented migration or compatibility policy. A new record type must not be introduced without updating both live append logic and replay logic. A new state index must be included in retention accounting, compaction, restoration, peer forgetting, peer counting, and restart tests.

## 18. Non-goals and prohibited assumptions

Do not describe this class as:

- a distributed consensus database;
- a multi-writer or multi-host shared store;
- a guarantee of exactly-once business processing;
- proof that a frame was delivered or acknowledged;
- an authentication or authorization database;
- a general-purpose event archive;
- a storage system for event payloads;
- a replacement for application transactions;
- a TCP server or network transport.

The correct guarantee is narrower and useful: **durable, bounded, monotonic peer delivery metadata and a retained event-identity deduplication window, reconstructed from a journal and integrated with caller-controlled application commit boundaries.**

## 19. Review checklist for future changes

Before merging a change to this component, verify:

- [ ] public declarations and implementation remain consistent;
- [ ] all public mutations validate inputs before persistence;
- [ ] every state transition is monotonic and idempotent where documented;
- [ ] append success is required before in-memory mutation;
- [ ] uncertain durability is not reported as a successful commit;
- [ ] live mutation and replay enforce identical invariants and quotas;
- [ ] every new state field is included in metrics, compaction, restore, forget, and peer counting;
- [ ] compaction preserves all high-water marks and retained identities;
- [ ] backups cannot alias or destroy the active journal;
- [ ] no secret, proof, key, or payload is written to diagnostics;
- [ ] tests verify reconstruction using a newly opened store;
- [ ] concurrency and process-lock behavior are covered;
- [ ] CMake ownership remains within Level 1 EventBus;
- [ ] no higher-level dependency is introduced;
- [ ] the documented delivery guarantee remains at-least-once unless a separately proven transaction protocol says otherwise.

---

**Document scope:** This document specifies the intended production contract and design requirements of `PeerStateStore.hpp`. It is not a claim that every listed requirement is already implemented or that the current implementation has been independently certified against every requirement. The implementation, tests, EventJournal contract, and distributed node integration remain the sources of truth for actual runtime behavior.
