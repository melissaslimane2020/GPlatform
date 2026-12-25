# PeerStateStore.cpp — Durable Distributed Peer-State Engine

> **Document status:** Normative target-state engineering specification. This document defines the behavior, invariants, storage semantics, and verification standard that the implementation is required to satisfy. It is not a claim that every requirement below is already implemented, tested, or independently verified.
>
> **Owning product:** GPlatform  
> **Architecture level:** Level 1 — Foundation  
> **Owning subsystem:** EventBus / Distributed Events  
> **Implementation:** `Levels/Level_1_Foundation/EventBus/src/Distributed/PeerStateStore.cpp`  
> **Public contract:** `Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/Distributed/PeerStateStore.hpp`  
> **Namespace:** `GPlatform::Events::Distributed`  
> **Language baseline:** C++20  
> **Persistence substrate:** `GPlatform::Events::EventJournal`

---

## 1. Mission and architectural position

`PeerStateStore.cpp` must implement the durable, bounded, restart-safe state authority used by the distributed EventBus node to preserve peer-scoped delivery progress and replay-protection history.

The store answers a narrow but critical question: **what progress has this local EventBus instance durably committed for this exact remote peer and logical stream?** Its answer must remain consistent across process restarts, retransmissions, duplicate frames, lost acknowledgements, compaction, and backup restoration.

The store owns four related state domains:

1. **Processed-event identity state:** retained event identities and their committed sequence values, scoped by peer, partition, and consumer.
2. **Processed-scope high-water marks:** the greatest durably committed processed sequence for each peer/partition/consumer scope.
3. **Outbound high-water marks:** the greatest sequence durably reserved for sending to a peer on a topic.
4. **Inbound high-water marks:** the greatest sequence durably committed as processed for a peer on a topic.

This implementation is a persistence and replay-state component. It is not a transport, dispatcher, authentication provider, payload database, consumer transaction manager, consensus system, or remote peer registry.

The design must preserve a strict distinction between *observed*, *reserved*, *received*, *processed*, and *acknowledged*. A sequence number is meaningful only inside its documented key space. A successful local journal commit is not proof that a remote side effect occurred.

## 2. Ownership and dependency boundaries

### 2.1 What this file owns

- Exact keying and monotonicity rules for peer-scoped state.
- Processed-event deduplication within bounded per-scope windows.
- Durable sent and received sequence high-water marks.
- Admission control before new peer, scope, topic, or identity state is persisted.
- Deterministic serialization of PeerStateStore journal payloads.
- Replay validation and reconstruction of all in-memory indexes.
- Administrative deletion of one peer's retained state.
- Consistent snapshots for compaction.
- Backup and restoration orchestration through EventJournal.
- Read-only logical-retention and physical-journal metrics.

### 2.2 What this file must not own

| Concern | Correct owner |
|---|---|
| Socket creation, TCP framing, reads, writes, connection lifetime | `Distributed::Transport` / `TcpTransport` |
| Frame layout, binary frame validation, checksum | `DistributedEventProtocol` |
| Peer authentication, authorization, encryption, proof validation, key rotation | `SecurityProvider` / `OpenSslSecurityProvider` |
| Event payload and schema serialization | Event envelope / serializer contracts |
| Event dispatch, handler execution, business effects | EventBus consumer/runtime |
| Atomicity of a consumer's business transaction | The consumer's durable transaction boundary |
| Outbox persistence and retry scheduling | `EventOutbox` and distributed retry components |
| ACK encoding and acknowledgement semantics | Distributed acknowledgement/protocol components |
| Global event-ID generation | Event identity owner |
| Peer discovery, membership, consensus, leader election | A separately owned distributed coordination service, if one is introduced |

The dependency direction is one-way: this implementation may depend on the public EventJournal and PeerStateStore contracts and the C++ standard library. It must not depend on Level 2 or higher project, asset, scene, gameplay, renderer, editor, or UI systems.

### 2.3 Security boundary

The store does not authenticate callers. Its methods are local persistence operations and must be called only after the distributed node has applied the relevant authentication and authorization policy. A journal entry must never be interpreted as proof that a peer is currently authenticated, connected, online, or authorized.

`ForgetPeer` is security-sensitive because it removes replay history. It is safe only after the corresponding peer credential/session has been revoked or otherwise rendered unusable. The store does not revoke credentials itself, and forgetting a peer must not be exposed as an unauthenticated remote command.

## 3. Public API contract

The public API is declared in `PeerStateStore.hpp`. The implementation must preserve its signatures and the following semantics.

### 3.1 Construction and lifetime

```cpp
explicit PeerStateStore(std::filesystem::path journalPath);
```

Construction must:

1. Take ownership of the supplied journal path by value.
2. Construct the EventJournal using its exclusive process-lock and filesystem contract.
3. Replay and validate the complete committed journal history.
4. Rebuild every in-memory index before the object becomes usable.
5. Fail construction if the journal cannot be opened, validated, or reconstructed consistently.

It must never silently replace a corrupt existing journal with an empty store. It must not expose a partially reconstructed object. Recovery errors should retain enough diagnostic context to identify the failed record class and recovery stage without logging secret material or untrusted payload contents.

The class is non-copyable. Its EventJournal owns the process-level journal lease for the lifetime of the store. Two independent store instances or processes must not concurrently mutate the same journal path unless the EventJournal contract explicitly permits that arrangement. Callers should share the intended store instance with the distributed node.

Destruction must be non-throwing through RAII. It must not perform an implicit destructive reset or silently compact away state.

### 3.2 Event inspection

```cpp
PeerEventDecision Inspect(
    const std::string& peer,
    const std::string& partition,
    const std::string& consumer,
    EventId eventId,
    std::uint64_t sequence) const;
```

Inspection is read-only. It must not append journal records, advance a high-water mark, refresh retention order, or otherwise mutate persistent or logical state.

| Decision | Required meaning |
|---|---|
| `New` | The event identity is not in the retained window and the supplied sequence is strictly newer than the processed high-water mark for the exact scope. |
| `Duplicate` | The same retained event identity is associated with exactly the same sequence. |
| `Stale` | The identity is not retained and its sequence is at or below the processed high-water mark. |
| `Conflict` | Input is invalid, or a retained identity is reused with a different sequence. |

An event identity paired with a different sequence is a conflict, not a duplicate. Once an old event identity has aged out of the bounded deduplication window, its sequence must still be rejected as stale when it is at or below the durable scope high-water mark.

The decision is a point-in-time observation, not a reservation. A caller must not assume that `Inspect` followed by a later commit is atomic. The commit operation is authoritative and must repeat all relevant validation while holding the store's synchronization lock.

Invalid identities include empty peer or consumer IDs, zero event IDs, zero sequences, and identifiers exceeding `MaxIdentityBytes`. Partition may be empty because the key model explicitly permits a default/empty partition. Topic emptiness is governed separately by the method and record compatibility rules below.

### 3.3 Commit a processed event

```cpp
bool CommitProcessed(
    const std::string& peer,
    const std::string& partition,
    const std::string& consumer,
    EventId eventId,
    std::uint64_t sequence);
```

A successful result means that the store has durably recorded the processed identity and advanced the exact scope high-water mark. It must mean all of the following:

- The journal append returned `JournalAppendStatus::Committed`.
- The identity/sequence pair is represented in the retained deduplication window.
- The scope's processed high-water mark equals the greatest committed sequence.
- Subsequent inspection of the retained identity and same sequence returns `Duplicate`.
- Reopening the store reconstructs the same logical state.

For a new identity, sequence must be strictly greater than the previous high-water mark for that exact peer/partition/consumer scope. Repeating the same retained identity with the same sequence is idempotently successful and must not create a second logical event. Reusing a retained identity with another sequence must fail. A different identity at an already committed or lower sequence must fail as stale.

This method may be called only after the consumer's business processing has durably committed. The store cannot make arbitrary business side effects atomic with the EventJournal append. If the business transaction and peer-state journal are separate durability domains, the integration must explicitly handle the crash window and must not advertise end-to-end exactly-once effects.

### 3.4 Combined processed-and-received commit

```cpp
bool CommitProcessedAndReceived(
    const std::string& peer,
    const std::string& partition,
    const std::string& consumer,
    const std::string& topic,
    EventId eventId,
    std::uint64_t sequence);
```

This is the preferred receive-side commit when the consumer's processed event and the transport receive progress refer to the same accepted frame and sequence.

The operation must represent both state transitions in one journal record. Replay must therefore observe either both changes or neither change. It must never reconstruct a processed identity without its corresponding receive high-water mark, or a receive high-water mark without its processed identity, for a record written by this operation.

For a new event, the method must validate the processed scope, event identity, topic, sequence monotonicity, peer/topic receive monotonicity, and all retention quotas before appending. The in-memory indexes may be updated only after the append is committed.

If the same retained event identity and sequence are submitted again, the method may complete a missing receive high-water update as an idempotent recovery path. It must reject an identity conflict, a stale processed sequence, a receive regression, or invalid input.

New application-facing calls require a non-empty topic. The on-disk replay contract may retain an explicitly documented legacy empty-topic representation where compatibility requires it; such compatibility must not weaken validation of new application input.

### 3.5 Processed high-water mark

```cpp
std::uint64_t LastSequence(
    const std::string& peer,
    const std::string& partition,
    const std::string& consumer) const;
```

Returns the committed processed high-water mark for one exact scope, or zero when no committed state exists. This is not a transport-wide sequence and must never be conflated with `LastReceivedSequence`.

### 3.6 Outbound sequence reservation

```cpp
std::uint64_t LastSentSequence(
    const std::string& peer,
    const std::string& topic) const;

bool CommitSent(
    const std::string& peer,
    const std::string& topic,
    std::uint64_t sequence);
```

Outbound state is keyed by the exact peer/topic pair. The caller must durably reserve a sequence before attempting transport I/O. This ordering prevents restart from reusing a sequence that may already have reached the remote endpoint.

A successful reservation does not prove that the network delivered the frame. A failed or interrupted send may leave a reserved sequence; retransmission and acknowledgement behavior belongs to the distributed delivery protocol. The store must never roll the reservation backward because a socket write failed.

For a valid non-empty peer and topic, sequence must be non-zero. A lower sequence is rejected. Repeating the current sequence is idempotently successful. A greater sequence is persisted before the in-memory high-water mark advances.

### 3.7 Inbound sequence commit

```cpp
std::uint64_t LastReceivedSequence(
    const std::string& peer,
    const std::string& topic) const;

bool CommitReceived(
    const std::string& peer,
    const std::string& topic,
    std::uint64_t sequence);
```

The inbound high-water mark means **application-committed receive progress**, not merely the last frame observed on a socket or decoded by the transport.

The caller must commit receive progress only after the corresponding application processing transaction is durable. Until that point, a process restart may legitimately cause redelivery under an at-least-once model.

Sequence must be non-zero and monotonic for the exact peer/topic pair. A lower sequence is rejected; an equal sequence is idempotently successful; a greater sequence is committed to the journal before the in-memory map changes.

The empty-topic representation is reserved for an explicitly defined legacy/default journal scope. New application-facing code should use a non-empty topic, and the compatibility rule must be tested rather than inferred.

### 3.8 Peer administration and queries

```cpp
bool ForgetPeer(const std::string& peer);
bool ContainsPeer(const std::string& peer) const;
std::size_t PeerCount() const;
```

`ForgetPeer` must durably append the peer-forgotten marker before removing any in-memory entries. If the append is not committed, all visible state must remain unchanged. The removal is exact by peer identity and must not affect another peer, even when topic, partition, consumer, or event IDs overlap.

`ContainsPeer` and `PeerCount` describe identities represented by at least one retained processed scope or peer/topic high-water mark. They do not describe online connectivity, authentication, authorization, or discovery membership. A peer with no retained state is absent even if a transport connection exists.

Peer IDs must be non-empty, opaque, exact-match identifiers within the configured byte bound. No implicit case folding, trimming, Unicode normalization, or path interpretation is permitted.

### 3.9 Retention and storage metrics

```cpp
PeerStateRetentionMetrics RetentionMetrics(const std::string& peer) const;
JournalStorageMetrics StorageMetrics() const noexcept;
```

Retention metrics report logical retained-state estimates for one peer:

- `processedScopes`: number of retained peer/partition/consumer scopes.
- `topics`: number of distinct topics represented across sent and received state.
- `eventIdentities`: number of retained deduplication identities.
- `retainedBytes`: bounded logical accounting estimate attributed to the peer.

The estimate is not exact allocator usage, RSS, fragmentation, or process memory. Its accounting model must be deterministic and documented. Physical journal file bytes and modification time come from EventJournal and must not be presented as per-peer logical retention.

Metrics are observational and must not mutate retention, compact the journal, or create missing peer state. An unknown peer returns zero-valued logical metrics.

## 4. State model and exact key spaces

The implementation must maintain independent key spaces:

| State | Exact key | Value |
|---|---|---|
| Processed identities | `(peer, partition, consumer, eventId)` | committed sequence |
| Processed high-water mark | `(peer, partition, consumer)` | greatest committed sequence |
| Sent high-water mark | `(peer, topic)` | greatest durably reserved sequence |
| Received high-water mark | `(peer, topic)` | greatest durably processed receive sequence |

Partition and consumer are part of the deduplication scope. They must not be collapsed into a peer-wide event-ID set: independent consumers and partitions may legitimately process separate ordered streams.

Topic is part of transport sequence state. A high sequence on one topic must not make a lower sequence on another topic stale. Sent and received maps are independent directions; one direction must not advance or overwrite the other.

Peer, partition, consumer, and topic values are opaque identifiers. Their exact byte strings are persisted and compared as supplied. Canonicalization, if required, belongs to the identity-producing layer and must be consistent for the lifetime of the stored history.

## 5. Normative invariants

The following invariants are mandatory for every mutation, replay, compaction, and restore path:

1. **Durability before success:** a mutating API returns true only after EventJournal reports `Committed`.
2. **No optimistic publication:** in-memory indexes are changed only after the associated append has committed.
3. **Monotonic progress:** processed, sent, and received high-water marks never decrease during ordinary operation.
4. **Exact identity mapping:** a retained event identity maps to one sequence within its exact scope.
5. **Conflict detection:** reuse of a retained event ID with another sequence is rejected.
6. **Bounded admission:** untrusted identifiers and event identities cannot create unbounded retained memory.
7. **Restart equivalence:** replay of a valid journal reconstructs the same logical state as the successful mutation history.
8. **Combined-commit atomicity:** a combined processed/received record reconstructs both indexes or neither.
9. **Peer isolation:** forgetting one peer cannot mutate another peer's state.
10. **Scope isolation:** partitions, consumers, and topics are independent exactly as defined by their keys.
11. **No false delivery claim:** sent reservation is not proof of remote delivery; receive observation is not proof of application processing.
12. **Fail-closed recovery:** malformed, inconsistent, unsupported, or out-of-order records prevent successful recovery.
13. **No silent truncation:** only EventJournal's explicitly supported incomplete-tail recovery may repair a journal; PeerStateStore must not reinterpret arbitrary corruption as an empty store.
14. **No callback under lock:** no arbitrary user callback or external observer may execute while the store mutex is held.
15. **Deterministic snapshot:** equivalent logical state produces an equivalent canonical compaction record set, apart from journal-assigned physical record sequence values.
16. **Administrative safety:** peer state is not forgotten until the owning security/session layer has revoked the peer's authority.

## 6. Bounded retention and denial-of-service resistance

The public constants in `PeerStateStore.hpp` are hard admission limits, not advisory tuning values:

| Limit | Required value | Purpose |
|---|---:|---|
| `MaxIdentityBytes` | 4,096 bytes | Bound each peer, partition, consumer, and topic identifier |
| `MaxRememberedEventsPerScope` | 4,096 identities | Bound deduplication window per processed scope |
| `MaxScopesPerPeer` | 256 scopes | Bound partition/consumer fan-out per peer |
| `MaxTopicsPerPeer` | 256 distinct topics | Bound transport topic fan-out per peer |
| `MaxRetainedBytesPerPeer` | 4 MiB | Bound logical retained state attributed to one peer |
| `MaxPeers` | 1,024 peers | Bound distinct peer identities represented in any state map |

Admission checks must run before journal append and before any in-memory insertion. A rejected quota operation must leave the journal and every logical index unchanged.

The peer count is the union of peer identities represented in processed, sent, or received state. Topic count is the union of distinct topics represented in sent and received state for one peer. Processed scope count counts exact peer/partition/consumer tuples. Event identity count counts retained event IDs, not all historical IDs ever seen.

When a scope exceeds its deduplication window, the oldest entries by committed sequence must be evicted deterministically. A stable tie-breaker, such as event ID, must make equal-sequence ordering deterministic. Evicting an identity must not reduce the scope high-water mark. Therefore an expired old event is classified as stale rather than new.

Quota accounting must be overflow-safe. It must reject a projected state size above the configured per-peer ceiling before writing. The documented retained-byte value is a logical estimate and must not be confused with the physical memory allocator's exact consumption.

The store must not silently evict an entire peer, scope, or topic merely to admit a new item. Any future eviction policy would change replay guarantees and therefore requires an explicit versioned contract and tests.

## 7. Journal record format and compatibility

PeerStateStore owns the semantic payload format for its record types; EventJournal owns the outer record framing, physical sequence, integrity checks, append durability, process lock, replay, and filesystem recovery.

### 7.1 Primitive encoding

All PeerStateStore payloads must use explicit, platform-independent byte encoding:

- Unsigned integers are encoded little-endian.
- Strings are encoded as a two-byte unsigned length followed by exactly that many bytes.
- String lengths must be validated against `MaxIdentityBytes` before allocation or assignment.
- A string field may be empty only where its record contract explicitly allows it.
- Event IDs and application sequence values are encoded as unsigned 64-bit little-endian integers.
- The payload must be consumed exactly; trailing bytes are invalid.
- No C++ object layout, padding, native endianness, or compiler ABI may enter the persisted format.

The parser must check every read boundary before advancing its cursor. Length arithmetic must be overflow-safe. A malformed record must stop replay and fail store construction; it must not be skipped as if it were an unknown optional field.

### 7.2 Record types

| Record type | Semantic payload | State transition |
|---|---|---|
| `PeerProcessed` | peer, partition, consumer, event ID, processed sequence | Add retained processed identity and advance processed scope high-water mark |
| `PeerProcessedReceived` | peer, partition, consumer, topic, event ID, sequence | Atomically add processed identity, advance processed scope high-water mark, and advance received peer/topic high-water mark |
| `PeerHighWatermark` | peer, partition, consumer, processed sequence | Restore/advance a processed scope high-water mark without reintroducing expired event identities |
| `PeerSent` | peer, topic, sent sequence | Advance outbound peer/topic high-water mark |
| `PeerReceived` | peer, topic, received sequence | Advance inbound peer/topic high-water mark |
| `PeerForgotten` | peer | Remove all retained processed, sent, received, and processed high-water state for that peer |

Record names and field order are persistent compatibility contracts. They must not be casually renamed or repurposed. A future incompatible format requires explicit versioning and a migration strategy that preserves replay guarantees.

### 7.3 Replay validation

Replay must validate each record's exact shape and semantics before publishing it into the reconstructed indexes:

- required identifiers are non-empty and within bounds, except explicitly permitted empty fields;
- event ID and sequence values are non-zero where required;
- payload length and field count match exactly;
- no trailing bytes exist;
- processed sequence progression is strictly increasing for new processed records;
- retained event identity reuse is not contradictory;
- sent and received high-water marks do not regress;
- peer/scope/topic quotas remain satisfied throughout replay;
- a high-watermark record cannot create an impossible scope or move progress backward;
- a forgotten peer removes all earlier state for that exact peer, and later records may establish new state only under the normal validation rules;
- unknown record types fail closed unless a future versioned compatibility policy explicitly defines them.

The order of records is semantically significant. Replay must apply them in physical journal order and must not reorder the original journal history.

## 8. Mutation transaction protocol

Every state-changing operation must follow the same disciplined sequence:

1. Validate arguments and identifier bounds without modifying state.
2. Acquire the PeerStateStore mutex.
3. Re-read the authoritative current state from the protected in-memory indexes.
4. Validate idempotency, monotonicity, identity conflicts, and all quotas.
5. Encode the complete record into a temporary byte buffer with checked lengths.
6. Call `EventJournal::AppendDetailed`.
7. If the result is not `Committed`, do not publish the proposed state in memory and return failure.
8. If committed, update all affected indexes as one protected logical transition.
9. Release the mutex.

The implementation must preserve the distinction between `NotCommitted` and `DurabilityUncertain` internally where diagnostics or recovery policy require it. A false return must never be presented as proof that no bytes reached storage when EventJournal reports uncertain durability. The caller must be able to recover by reopening/replaying the journal and inspecting the authoritative state.

No operation may publish one half of a combined transition. Allocation failures while preparing the record must leave state unchanged. If allocation can fail during post-append index publication, the design must avoid a state where the durable journal committed but the live object remains inconsistent; this may require preparing all allocations or a safe recovery/poisoning strategy before the append boundary.

## 9. Thread-safety and lock discipline

All public operations must have a documented thread-safety guarantee. The store is intended to be safe for concurrent callers through one shared instance.

- One internal mutex protects all peer-state maps and all compound invariants.
- A read operation takes the lock while reading a consistent snapshot.
- A mutation holds the lock across validation, journal append, and in-memory publication so two callers cannot commit conflicting sequence transitions.
- Compaction and restoration exclude concurrent reads and writes for the duration of their snapshot/replace operation.
- EventJournal has its own synchronization and process lock. Lock ordering must remain one-way: PeerStateStore mutex before EventJournal's internal operation lock. EventJournal must not call back into PeerStateStore.
- No user callback, transport operation, authentication provider, event handler, or arbitrary external code may execute while the PeerStateStore mutex is held.
- Do not return references, iterators, or pointers into protected maps.
- `StorageMetrics` must honor EventJournal's own thread-safety contract even though it does not need to inspect the peer maps.

The coarse-grained lock is acceptable as the correctness baseline. If contention later justifies finer-grained locking, that change must preserve atomic cross-map transitions, deterministic peer deletion, and the documented lock order. It must be supported by ThreadSanitizer/stress evidence rather than intuition.

## 10. Recovery and restart semantics

Construction is a full state reconstruction boundary. It must begin from empty private indexes, replay the journal in order, and publish the object only if the entire valid history is accepted.

Recovery must not:

- silently skip a malformed PeerStateStore record;
- reset a high-water mark to zero;
- reinterpret a stale event as new;
- infer successful application processing from a received socket frame;
- infer remote delivery from an outbound reservation;
- accept a contradictory event-ID/sequence mapping;
- accept quota violations merely because they were present in a historical journal.

If EventJournal repairs a demonstrably incomplete final tail under its own documented recovery policy, PeerStateStore must rebuild from the recovered valid prefix and retain the recovery report through the journal diagnostics surface. PeerStateStore must not implement a second, weaker physical journal repair mechanism.

A crash before a committed append must not advance logical state. A crash after a committed append must be reflected after restart. If durability is uncertain, restart/replay is the authority; an in-memory guess must not be used to claim success.

## 11. Compaction and backup

### 11.1 Compaction

```cpp
bool Compact(const std::filesystem::path& backupPath, std::string& error);
```

Compaction must produce a canonical snapshot that preserves all current logical guarantees while removing obsolete journal history.

Required order:

1. Acquire the store mutex and establish a stable snapshot.
2. Create the requested backup using EventJournal's backup contract.
3. Construct a replacement record set from the current logical indexes.
4. Emit retained processed identities in deterministic sequence order with a deterministic tie-breaker.
5. Emit one `PeerHighWatermark` record per processed scope so the high-water mark survives even when older event identities have expired.
6. Emit current sent and received high-water marks.
7. Rewrite the journal atomically through EventJournal.
8. Report failure with the original journal preserved according to EventJournal's replacement contract.

The snapshot must include every state domain. It must not serialize only the deduplication window and lose a higher processed sequence, nor omit sent/received progress. The resulting journal must replay to the same logical state as before compaction.

Backup creation must not overwrite an unrelated existing backup unless EventJournal's contract explicitly allows it. The caller must choose a safe backup destination and manage its retention. Error messages must identify the failed stage without exposing sensitive identifiers unnecessarily.

### 11.2 Restore

```cpp
bool RestoreBackup(const std::filesystem::path& backupPath, std::string& error);
```

Restore must use EventJournal's validated restore operation, then rebuild all peer-state indexes from the restored journal. It must not trust a backup solely because the file exists or has the expected name.

If restore or replay fails, the method must report failure and must not expose partially restored indexes as valid state. The implementation must define whether the live object remains usable or transitions to an explicit failed/poisoned state; it must never continue serving stale pre-restore maps while the underlying journal has been replaced with different content.

Backup/restore compatibility must be tested across the supported application version window. A backup produced by an unsupported future format must fail closed with a diagnostic, not be partially interpreted.

## 12. Error handling and diagnostics

The boolean mutation APIs must remain conservative: `true` means the documented durable transition is complete; `false` means the requested transition was not established as committed by this call. The implementation must not silently convert journal errors, quota failures, malformed state, allocation failures, or invalid input into success-shaped defaults.

Diagnostics should distinguish at least:

- invalid or oversized identity;
- zero event ID or sequence;
- duplicate/idempotent operation;
- stale sequence;
- conflicting event identity;
- peer/scope/topic/event-window quota rejection;
- journal append not committed;
- durability uncertain;
- malformed or unsupported replay record;
- journal lock/open/recovery failure;
- backup creation failure;
- snapshot encoding failure;
- atomic rewrite failure;
- backup validation/restore failure.

The public API may continue returning bool/enum for compatibility, but internal error context and the EventJournal diagnostic surface should retain enough detail for callers and operators. Never include credentials, proofs, cryptographic material, payload bytes, or unbounded attacker-controlled strings in diagnostics.

## 13. Performance and resource behavior

The implementation should favor predictable bounded work over unbounded convenience:

- Lookups should be logarithmic in the relevant ordered map sizes.
- Admission accounting must remain bounded by the configured peer and per-peer state limits.
- Deduplication eviction should touch only the affected scope.
- Peer deletion may scan retained maps but must remain bounded by global limits.
- Compaction is an explicit maintenance operation and may be more expensive than normal reads/writes.
- The store must not retain event payloads; only identifiers and sequence metadata belong here.
- No background thread is owned by this class.
- No implicit timer, network call, retry loop, or asynchronous cleanup is permitted.

Benchmarks should measure lookup latency, append latency, contention, replay time, compaction time, and retained-memory estimate at realistic and maximum supported cardinalities. Performance targets must be recorded as measured values for named hardware/build configurations, not invented in this document.

## 14. Integration contract with Distributed::Node

The distributed node is the caller and policy coordinator. The intended interaction is:

### Outbound

1. Validate destination identity, topic, frame, and security policy in the node.
2. Read or validate sequence state for the exact peer/topic.
3. Durably reserve the outbound sequence through `CommitSent`.
4. Perform transport I/O.
5. Record transport outcome in the appropriate delivery/diagnostic path.
6. Never roll back the durable sequence because the send failed.

The outbox and retry worker own whether and when a message is retried. PeerStateStore owns only the monotonic sequence reservation.

### Inbound

1. Receive a complete bounded frame.
2. Authenticate and authorize the peer/topic and verify frame protection before trusting the frame.
3. Validate frame structure and sequence.
4. Use processed-state inspection to classify new, duplicate, stale, or conflicting event identity.
5. Execute the consumer's durable processing transaction.
6. Commit processed identity and receive progress together where the identities refer to the same frame.
7. Acknowledge only according to the distributed acknowledgement contract and only after the required durable boundary.

A frame observed by the socket is not yet an application-committed receive. A duplicate must not repeat the business side effect. A conflicting identity must be rejected and surfaced as a protocol/security-relevant event. A lost ACK may cause retransmission; the retained identity and sequence must make that retransmission safely classifiable.

The node must not hold its own unrelated locks while calling arbitrary external handlers. The lock ordering between Node and PeerStateStore must be documented and must not create a cycle.

## 15. Security and threat model

PeerStateStore is exposed indirectly to data derived from remote peer and topic identifiers. It must assume those values may be adversarial even after authentication.

Threats and required controls:

| Threat | Required control |
|---|---|
| Memory exhaustion through identifier fan-out | Per-identifier, per-peer, per-scope, per-topic, and global peer limits |
| Oversized length fields in journal payloads | Check length before allocation/copy; reject above the identity limit |
| Integer overflow in quota accounting | Checked addition/multiplication and bounded counters |
| Replay of old frames | Durable high-water marks and retained identity window |
| Event ID reused with a different sequence | Conflict result and no state mutation |
| Cross-peer state deletion | Exact peer-key matching and peer-isolation tests |
| Journal tampering/corruption | EventJournal integrity/recovery contract plus strict semantic replay |
| Unauthorized state erasure | Local administrative boundary; revoke credential/session before ForgetPeer |
| Information disclosure | No payload, proof, key, or secret persistence in peer-state records |
| Crash between append and memory update | Append commit boundary, replay authority, and post-append allocation strategy |
| Malicious/unknown record type | Fail-closed replay and explicit format evolution |

The journal may contain peer identifiers, topic names, partition names, consumer names, event IDs, and sequence values. These values may themselves be sensitive operational metadata. File permissions, backup access, retention, and incident-response policy must protect the journal and its backups accordingly.

## 16. Test and verification requirements

The test suite must prove behavior, not merely that methods return plausible values. Tests must use isolated temporary directories and unique journal paths, clean up files and lock artifacts, and avoid dependence on a developer's existing journal state.

### 16.1 Unit and contract tests

- New event is classified as `New`.
- Exact retained identity/sequence is `Duplicate`.
- Same identity with another sequence is `Conflict`.
- Lower/equal sequence with an expired or unknown identity is `Stale`.
- A strictly increasing new sequence commits and advances only its exact scope.
- Idempotent repeats do not create contradictory records.
- Empty/oversized peer, partition, consumer, and topic values follow the documented per-method contract.
- Zero event IDs and zero sequences are rejected.
- Different partitions, consumers, peers, and topics remain isolated.
- Peer count, topic count, scope count, event-window, and retained-byte limits reject the first over-limit insertion.
- Rejected quota operations leave every map and the journal unchanged.
- ForgetPeer removes all state for one peer and preserves all other peers.
- ContainsPeer and PeerCount reflect the union of retained state.

### 16.2 Durability and failure injection

- Reopen after every successful mutation and verify equivalent state.
- Inject failure before journal write and prove no state is published.
- Inject failure after write but before flush and verify the uncertain outcome is not reported as committed.
- Verify restart/replay resolves uncertain outcomes without sequence rollback.
- Fail allocation/encoding before append and prove no mutation.
- Exercise the post-append publication failure strategy so the live object cannot diverge silently from the committed journal.
- Verify constructor failure for malformed payloads, unknown record types, sequence regression, duplicate conflicting identities, and quota-violating history.

### 16.3 Combined commit and crash windows

- Successful combined commit reconstructs processed and received indexes together.
- Failed combined append reconstructs neither transition.
- Repeated combined commit is idempotent.
- Same event ID with a different sequence is rejected.
- Receive high-water regression is rejected.
- Simulate a crash after consumer commit but before peer-state commit and verify the documented redelivery/idempotency path.
- Simulate a crash after peer-state commit but before ACK and verify retransmission is classified as duplicate.

### 16.4 Compaction and restore

- Compact then reopen and compare every logical index and metric.
- Verify high-water marks survive when old event IDs have been evicted.
- Verify sent and received state survives compaction independently.
- Verify backup bytes remain usable after a successful rewrite.
- Restore a valid backup and compare logical state.
- Reject a malformed, truncated, unsupported, or quota-invalid backup without exposing partial state.
- Inject backup and rewrite failures and verify the original journal remains recoverable.
- Test backup-path collisions and filesystem permission failures.

### 16.5 Concurrency and stress

- Concurrent commits to one scope cannot regress or duplicate sequence state.
- Concurrent commits to independent scopes preserve isolation.
- Concurrent ForgetPeer and writes have a deterministic serial outcome.
- Reads concurrent with writes return a consistent point-in-time value.
- Compaction excludes concurrent mutation and produces a complete snapshot.
- Repeated open/close and process-level lock contention behave according to EventJournal's contract.
- Run ThreadSanitizer where supported and stress the maximum configured peer/scope/topic cardinalities.

### 16.6 Integration and security

- Distributed::Node reserves outbound sequence before transport I/O.
- Failed transport send does not roll back the reservation.
- Inbound receive is not durably committed before consumer processing.
- Duplicate retransmission does not repeat the consumer side effect.
- Authentication/authorization failure cannot mutate PeerStateStore.
- ForgetPeer is invoked only after credential/session revocation in the owning administrative workflow.
- End-to-end process restart and lost-ACK scenarios preserve the stated delivery guarantees.

The EventBus build currently registers distributed coverage through targets such as `DistributedEventTests`, `DistributedReliabilityTests`, `DistributedProcessIntegrationTests`, and the EventJournal tests when the corresponding test profile is enabled. Any new dedicated PeerStateStore test target must be registered in the owning EventBus test CMake file. Test-file presence is not evidence that the tests were executed.

## 17. Build, packaging, and compatibility

The implementation belongs to the `GPlatformLevel1EventBus` CMake target and must remain compiled as C++20. The public PeerStateStore header must remain self-contained and installed with the EventBus public headers.

Changes to record types, field order, empty-string compatibility, sequence semantics, quota values, or compaction ordering are persistence-contract changes. They require:

- a documented compatibility decision;
- migration or explicit rejection behavior;
- tests against existing journal fixtures;
- backup/restore coverage;
- review of Distributed::Node callers and downstream consumers.

No absolute developer path, machine-specific journal, secret, generated build output, or local test artifact may be committed.

## 18. Operational lifecycle

The owning distributed-node/runtime composition is responsible for:

- choosing a stable, private, writable journal location;
- ensuring the directory exists with restrictive permissions;
- creating one intended store instance per journal ownership domain;
- sharing that instance with the relevant node(s);
- stopping new operations before shutdown and allowing in-flight durable commits to finish;
- handling constructor/recovery failure as a service readiness failure;
- monitoring retention and journal storage metrics;
- scheduling compaction according to measured journal growth and recovery-time objectives;
- retaining and protecting backups according to an explicit operational policy;
- revoking peer credentials/sessions before administrative state deletion.

PeerStateStore itself must not create a background scheduler, network listener, health server, or retention policy daemon.

## 19. Definition of done

This implementation is complete only when all of the following are true:

1. Every public method implements the contract in this document.
2. All persistent record payloads are deterministic, bounded, and version-compatible.
3. Replay either reconstructs a valid complete state or fails closed with useful diagnostics.
4. Successful operations are durable before success is returned.
5. No failed or uncertain append is published as committed in memory.
6. Deduplication, monotonicity, and peer/topic isolation hold under concurrency.
7. Quotas prevent unbounded state growth without silently weakening replay protection.
8. Compaction and backup/restore preserve every logical state domain.
9. Distributed::Node uses the store at the correct send and receive commit boundaries.
10. Security and administrative boundaries prevent unauthenticated replay-state deletion.
11. Unit, failure-injection, recovery, concurrency, integration, and security tests are registered and executed in supported environments.
12. Build, test, and platform evidence is reported precisely; unexecuted checks are explicitly marked **Not run**.
13. The public API, implementation, tests, CMake registration, and documentation agree.
14. The work is committed to the canonical `main` branch and the remote file is re-read to verify the delivered content.

**Final principle:** PeerStateStore is the durable memory of distributed delivery progress, not the distributed system itself. Its value lies in refusing to forget what has been committed, refusing to invent what has not, bounding what it retains, and making every recovery decision deterministic and auditable.
