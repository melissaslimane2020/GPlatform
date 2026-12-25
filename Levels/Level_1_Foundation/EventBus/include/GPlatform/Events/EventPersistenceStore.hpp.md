# EventPersistenceStore — Public Contract and Engineering Reference

**Canonical header:** `include/GPlatform/Events/EventPersistenceStore.hpp`  
**Owning system:** Level 1 — Foundation / EventBus  
**Public namespace:** `GPlatform::Events`  
**Language baseline:** C++20  
**Primary implementation dependency:** `EventJournal`  
**Document status:** Normative design contract for the public facade

---

## 1. Purpose

`EventPersistenceStore` is the small, stable persistence-facing facade for appending opaque, typed event records to a durable local journal and replaying those records in journal order.

Its purpose is deliberately narrower than the EventBus as a whole:

- accept a record type and an already-serialized byte payload;
- append that record through the canonical `EventJournal`;
- expose ordered replay through a visitor;
- expose the journal's committed sequence watermark;
- keep callers independent of the journal's physical file format and low-level storage implementation.

The class is not an event dispatcher, broker, database, event serializer, schema registry, checkpoint coordinator, outbox, audit store, dead-letter queue, or distributed transport. It must remain a focused adapter over the journal rather than grow into a second persistence subsystem.

The public contract must make one distinction unmistakable:

> A record being durably appended to this local journal is not the same thing as the event being delivered, processed, acknowledged, or committed by an external consumer.

## 2. Architectural ownership

### 2.1 Canonical owner

The EventBus system in Level 1 owns the event-persistence abstraction and its integration with the EventJournal. The implementation of the on-disk journal format, append serialization, checksum validation, process lock, tail recovery, replay scanning, rewrite, backup, restore, and storage metrics belongs to `EventJournal`.

`EventPersistenceStore` owns only the facade-level contract and its `EventJournal` member. It must not implement a second file format, maintain a second sequence counter, or independently coordinate file locking and recovery.

### 2.2 Responsibility split

| Component | Owns | Must not become |
|---|---|---|
| `EventPersistenceStore` | Narrow public Store/Read/LastSequence facade and its journal lifetime | A second journal engine, dispatcher, broker, or domain database |
| `EventJournal` | Physical append-only journal, record framing, checksums, contiguous journal sequence, process lock, replay scan, incomplete-tail recovery, rewrite/backup/restore | Event routing, consumer business state, schema policy, or external delivery |
| `EventSerializer<T>` | Encoding and decoding a typed event payload | Journal framing, file access, or sequence allocation |
| `EventSchemaRegistry` / schema contracts | Event type/version compatibility and payload policy | Physical persistence |
| `EventOutbox` | Durable outbound delivery state, acknowledgement, retry, idempotency retention | A generic replacement for this facade |
| `EventCheckpointStore` | Per-consumer/per-stream progress cursors | The event record store or delivery acknowledgement |
| `EventAuditStore` | Durable audit metadata, access-controlled queries, and retention | General event-payload persistence |
| `EventDeadLetterStore` | Failed-delivery records, redrive and dead-letter audit | General-purpose journal access |

The facade must not expose mutable references to the journal, its internal mutex, its file stream, or its record buffers.

### 2.3 Dependency direction

The intended dependency direction is:

```text
Event producer / EventBus integration
          |
          | serialized type + payload
          v
EventPersistenceStore
          |
          v
EventJournal
          |
          v
Operating-system file and process-lock primitives
```

Serialization, schema validation, authorization, redaction, routing, retry policy, and consumer transaction semantics remain in their owning components. The facade accepts opaque bytes and a type label; it does not infer the meaning of the payload.

The EventBus remains a Level 1 foundational service. Higher levels may consume its public target and public headers, but Level 1 must not acquire dependencies on Level 2–10 domain models.

## 3. Public API surface

The public header is expected to remain a declaration-only, independently includable C++20 interface with the following shape:

| Member | Contract |
|---|---|
| `EventPersistenceStore(std::filesystem::path path)` | Construct the facade and its owned journal for the supplied persistent file path. |
| `bool Store(std::string type, std::span<const std::byte> payload, std::uint64_t* sequence = nullptr)` | Append one typed opaque record. Return true only when the journal reports a committed append. |
| `bool Read(const std::function<bool(const JournalRecord&)>& visitor, std::string& error) const` | Replay records in physical journal sequence order and stop when the visitor returns false. |
| `std::uint64_t LastSequence() const noexcept` | Return the journal's current last committed sequence watermark. |

The facade must not expose `EventJournal` implementation methods merely for convenience. If future requirements need backup, restore, rewrite, detailed append status, recovery reports, or storage metrics, those capabilities must be added only after an explicit API/ownership review. A new facade method must delegate to the journal; it must not duplicate the underlying algorithm.

### 3.1 Header hygiene

The header must:

- use `#pragma once` or an equivalent single-inclusion guard;
- include the declarations required by its public signatures directly or through the canonical `EventJournal.hpp` dependency;
- avoid relying on incidental transitive includes for standard-library types used in the API;
- remain free of platform headers, file-format constants, OS handles, private parser structures, and implementation-only utilities;
- avoid global namespace pollution and keep declarations in `GPlatform::Events`;
- preserve a stable include spelling: `GPlatform/Events/EventPersistenceStore.hpp`;
- expose no duplicate public event, journal, sequence, or serializer type.

The implementation belongs in the owning EventBus target if non-inline behavior is introduced. The facade should not become header-only merely to avoid registering its implementation in CMake.

## 4. Record model and identity

A persisted record consists of:

1. **Journal sequence:** a monotonically increasing, contiguous, one-based position assigned by `EventJournal` within this journal file.
2. **Type:** a non-empty, bounded type label identifying the record's logical encoding/schema family.
3. **Payload:** an opaque byte sequence supplied by the caller and preserved exactly.

The journal sequence is a storage-order cursor. It is not an `EventId`, correlation ID, causation ID, producer sequence, consumer checkpoint, timestamp, or globally unique identifier.

A sequence is meaningful only within the lifetime/history of the specific journal. Rewriting/compacting a journal may produce a new contiguous physical sequence for the retained records. Consumers must not treat physical journal sequence numbers as permanent domain identities.

The type label is part of the durable record contract. A producer must not reuse a type label for incompatible payload layouts without an explicit versioning strategy. Prefer stable, versioned type names or a versioned envelope whose compatibility rules are owned by the Event schema system.

The payload must be serialized before calling `Store`. The facade must not reinterpret host object memory, persist pointers, serialize compiler-specific object layouts, or assume that arbitrary C++ objects are portable across process versions.

## 5. Store semantics

### 5.1 Validation and admission

Before appending, the facade must preserve the journal's validation limits and reject invalid input without silently modifying the caller's payload:

- the type must not be empty;
- the type length must fit the journal's encoded type-length field;
- the payload must not exceed `EventJournal::MaxRecordPayloadBytes`;
- the append must respect the journal's maximum file-size limit;
- the journal must be in a healthy state;
- the sequence counter must not be exhausted.

The journal is the final authority for these limits. The facade must not publish independent constants that can drift from the implementation.

### 5.2 Commit boundary

A successful `Store` means the underlying journal returned `JournalAppendStatus::Committed`. The journal writes a framed record with a sequence and checksum, flushes the stream, and requests the platform's durable flush operation. On supported POSIX paths, creation of a new journal also requires syncing the containing directory; Windows uses the corresponding file-buffer flush and write-through behavior in the journal implementation.

A successful return does not mean:

- an EventBus subscriber received the event;
- a handler completed successfully;
- a remote peer received or acknowledged the event;
- a consumer checkpoint advanced;
- an application-level transaction committed;
- the event is guaranteed to be retained forever.

Retention, backup policy, disk quotas, and lifecycle ownership must be defined by the system that owns the particular journal instance.

### 5.3 Sequence output

When `sequence` is non-null, it is an output parameter. It must be written only after a committed append and must receive the exact journal sequence assigned to that record.

On validation failure, write failure, or uncertain durability, the caller must not interpret an unchanged or absent output value as a safe replacement identity. The caller must not retry by inventing a new event identity merely because the convenience method returned false.

### 5.4 Honest failure semantics

`EventJournal` distinguishes three append outcomes:

- `Committed`: the append crossed the journal's commit boundary;
- `NotCommitted`: the append did not commit and the journal could establish that result;
- `DurabilityUncertain`: bytes may have reached the file, but the implementation cannot prove the required durability outcome or safely continue.

The current boolean facade can represent only success/failure. Therefore, false must be treated conservatively: it is not a universal proof that no bytes were written. After an uncertain outcome, the owning lifecycle should stop using the affected instance, reopen/recover the journal, and reconcile by the original logical event identity before deciding whether to retry.

If callers need to distinguish all three outcomes, a future API should expose a typed result that preserves `JournalAppendStatus`; it must not collapse uncertainty into a misleading `NotCommitted` result.

## 6. Read and replay semantics

`Read` delegates to `EventJournal::Replay`. A successful replay:

- visits records in ascending physical journal sequence;
- validates record framing, supported journal version, contiguous sequence, payload limits, and checksum;
- supplies a temporary `JournalRecord` value to the visitor;
- returns false when the visitor is empty, rejects a record, or the scan detects invalid/incomplete data.

The visitor receives a borrowed reference valid only for the duration of that callback. A consumer that needs a record after the callback returns must copy or move the required data into storage it owns. It must never retain the address of the callback's `JournalRecord`, its string buffer, or its payload buffer.

### 6.1 Callback and locking rule

The current journal replay implementation serializes replay with the journal mutex and invokes the visitor during the scan. The visitor must therefore be bounded, deterministic where practical, and must not call back into the same journal/facade in a way that attempts to acquire the same lock. It must not block on unrelated work, perform unbounded I/O, wait for worker completion, or call arbitrary application code with unknown lock behavior.

The visitor's false return is an intentional early-stop signal. It is not proof that the journal is corrupt. The caller should distinguish visitor-requested termination from storage/validation failure in its own control flow and should not report a partial scan as a complete recovery.

If a future requirement needs callbacks to run outside the journal lock, implement a separately specified snapshot/batched replay contract with bounded memory and explicit consistency semantics. Do not silently change the existing callback lifetime or ordering contract.

### 6.2 Replay is not consumer acknowledgement

Reading a record does not delete it, acknowledge it, or advance a durable consumer cursor. A consumer that requires resumable progress must use the canonical `EventCheckpointStore` and define the relationship between processing effects and checkpoint commits. A consumer that requires reliable outbound delivery must use the Outbox workflow rather than treating `Read` as a delivery queue.

## 7. Journal format, integrity, and recovery boundary

The file format is owned exclusively by `EventJournal`. The facade must neither parse nor generate its bytes directly.

The journal implementation currently defines a versioned record header containing a magic value, format version, type length, payload length, sequence, and CRC-32 checksum. The checksum covers the sequence, type bytes, and payload bytes. Records are expected to form a contiguous sequence beginning at one.

Recovery distinguishes an incomplete final tail from corruption in a complete record:

- a truncated final header or final record may be recoverable by preserving a backup and truncating to the last valid record boundary;
- an invalid header, non-contiguous sequence, oversized record, or checksum mismatch is not silently repaired;
- a journal that cannot be validated must fail construction/replay rather than return a plausible but incomplete history.

This distinction is essential. Automatically discarding a complete record with a checksum mismatch could convert storage corruption into silent data loss.

The facade must surface constructor/replay failure to its owner and must not swallow exceptions from journal construction or fabricate an empty history when recovery fails.

## 8. Concurrency, ownership, and lifecycle

### 8.1 Object ownership

The facade owns its `EventJournal` by value. The journal owns its process-lock lease and synchronization state. Callers own the input payload and any data copied from replay records.

The path supplied at construction identifies the journal resource. The owning service must ensure that different logical stores do not accidentally share the same path.

### 8.2 Thread safety

Thread-safety guarantees are inherited from `EventJournal`:

- append and replay are serialized by the journal's internal mutex;
- sequence allocation is performed by the journal under that synchronization;
- `LastSequence` returns a synchronized value snapshot;
- concurrent calls must not depend on ordering between threads beyond the journal's actual serialized append order.

The facade must not introduce an unsynchronized shadow sequence counter or expose internal mutable state.

A caller that needs a transaction spanning multiple records, a record plus checkpoint, or a record plus an application database update must use an explicitly designed transactional owner. Separate calls to `Store` do not form an atomic multi-record or cross-system transaction.

### 8.3 Cross-process exclusion

The journal acquires an operating-system process lock associated with the journal path and holds it for the journal object's lifetime. A second process attempting to own the same journal must fail rather than concurrently append/rewrite it without coordination.

This is exclusive single-owner access, not distributed consensus or multi-writer support. Applications must not copy a live journal file and continue writing both copies as if they shared a sequence space.

### 8.4 Shutdown and destruction

The owner must stop producers and readers before destroying the facade. No callback may outlive the call to `Read`; no caller may retain references into journal-owned buffers. Destruction releases the journal's process lock through normal RAII.

The facade must not start background threads, retry workers, timers, or hidden maintenance tasks. Those belong to the EventBus lifecycle or the specialized component that owns the corresponding workflow.

## 9. Error handling and diagnostics

The facade must preserve the failure information available from the journal and must not convert exceptions, corruption, or uncertain durability into success.

Expected failure classes include:

- invalid or oversized type/payload;
- inaccessible path, missing parent directory, or permission failure;
- another process already owning the journal;
- disk-full or other write/flush failure;
- uncertain durability after a partial or completed write;
- unsupported or invalid journal format;
- checksum mismatch or non-contiguous sequence;
- incomplete tail recovery failure;
- visitor rejection or empty visitor;
- sequence/file-size limit reached.

Errors must be actionable but must not include payload contents, secrets, credentials, or sensitive event fields. The facade should not add a second logging pipeline. The owner may report structured failures through Level 1 diagnostics and tracing, while preserving the original error category and journal path context subject to path-redaction policy.

## 10. Security and data governance

The facade persists exactly the bytes it is given. It cannot determine whether a payload contains personal data, credentials, proprietary assets, or other restricted information.

Therefore, the producer/schema owner must classify, validate, minimize, redact, encrypt where required, and apply retention policy before selecting this persistence path. The facade must not claim encryption-at-rest, tenant isolation, authorization, or secure deletion unless those properties are provided and verified by the actual storage owner.

File-system permissions, directory ownership, backup protection, and access to the journal path are part of the deployment security boundary. A journal file and its backups must be protected at least as strongly as the most sensitive payload they contain.

The facade must not persist raw pointers, process-local handles, uninitialized padding, or compiler-dependent object representations.

## 11. Performance and resource bounds

The facade should remain allocation-light and should not add a second in-memory copy of the complete journal. The journal's replay scanner reads one record at a time and exposes a peak parser-buffer metric internally; the facade should preserve streaming replay rather than materializing all records in a vector.

Performance expectations must be measured, not asserted from the existence of a journal:

- append latency at representative payload sizes;
- durable-flush latency on supported filesystems;
- replay throughput and peak parser-buffer usage;
- behavior near maximum record and file limits;
- contention under concurrent append/read calls;
- recovery time for a large valid journal and a journal with an incomplete tail.

Backpressure and disk quota policy belong to the owner. The facade must return failure rather than silently drop records or weaken durability when the storage limit is reached.

## 12. Relationship to adjacent EventBus facilities

| Facility | Correct relationship |
|---|---|
| `EventJournal` | The sole physical persistence engine used by this facade. |
| `EventSerializer<T>` | Produces/consumes the opaque payload bytes before/after persistence. |
| `EventSchemaRegistry` | Defines type/version compatibility and schema constraints; the facade stores the supplied type/payload without interpreting them. |
| `EventId` | Logical event identity; distinct from the journal sequence. |
| `EventOutbox` | Specialized durable delivery state machine built over a journal, including pending state, acknowledgements, retry metadata, and deduplication retention. |
| `EventCheckpointStore` | Durable consumer progress keyed by consumer and stream scope. |
| `EventAuditStore` | Durable, access-controlled audit metadata; intentionally separate from general payload storage. |
| `EventDeadLetterStore` | Durable failed-delivery quarantine and redrive history. |
| `EventHistory` | Bounded diagnostic history; not a substitute for durable persistence. |
| `EventRecoveryManager` | Coordinates recovery workflows owned by the EventBus; it does not redefine the journal format. |

Do not route all these specialized stores through `EventPersistenceStore` merely to centralize file access. Each store has its own state machine and invariants; the common physical journal primitive is `EventJournal`.

## 13. Required verification

A production-quality facade must have focused tests at its owning EventBus boundary. Tests should use isolated temporary directories and deterministic fault injection where available. They must never rely on a developer's persistent data directory.

### 13.1 API and contract tests

- The header compiles when included by itself in a minimal C++20 translation unit.
- Construction rejects an empty path and reports an unavailable/invalid journal.
- Store accepts a valid type/payload and returns the exact assigned sequence.
- Store rejects an empty type, an oversized type, an oversized payload, and a full journal without reporting success.
- Null and non-null sequence output pointers behave correctly.
- Multiple successful appends produce strictly increasing contiguous journal sequences.
- LastSequence matches the last committed record and remains stable when no append occurs.

### 13.2 Replay tests

- Read returns every committed record exactly once in append order.
- Type and payload bytes are preserved exactly, including zero bytes and arbitrary binary values.
- An empty visitor fails with an actionable error.
- A visitor can stop early and the call does not claim a complete replay.
- A visitor that copies a record can safely use the copy after the callback returns.
- Corrupt headers, bad checksums, invalid versions, non-contiguous sequences, and truncated tails follow the journal's documented recovery/failure behavior.
- A replay failure never fabricates a successful empty result.

### 13.3 Durability and failure-injection tests

- Failure before write does not advance the committed sequence.
- Failure after write but before durable flush is surfaced conservatively.
- A failed rollback or uncertain flush poisons the journal instance against unsafe continued writes.
- Reopening after a clean committed append replays the record.
- Reopening after a simulated incomplete tail preserves valid prefix records and reports the repair/backup outcome through the journal's recovery contract.
- A checksum mismatch in a complete record is rejected rather than silently truncated.
- Backup/restore/rewrite behavior remains covered by EventJournal's own tests and is not reimplemented in facade tests.

### 13.4 Concurrency and lifecycle tests

- Concurrent appends yield unique, contiguous journal sequences.
- Concurrent reads/appends obey the journal's serialization contract.
- A second process cannot acquire the same journal lock while the first owner is alive.
- The lock becomes available after the owner is destroyed.
- A visitor that attempts forbidden re-entrant access is detected/documented by the test strategy and must not deadlock the test suite.
- Destruction releases all owned resources and does not leave a background worker.

### 13.5 Integration and performance tests

- EventBus integration persists only records that its owning delivery policy designates for persistence.
- A consumer checkpoint is not advanced merely because Read returned a record.
- Outbox acknowledgement and retry behavior remain in Outbox tests, not duplicated as facade behavior.
- Benchmarks cover append/replay cost and report payload sizes, compiler/build mode, storage environment, and flush policy.

Tests must prove behavior, not merely construction or non-empty output. The owning system's CMake test registration must include any new facade test source without changing production dependencies or enabling optional test profiles by default.

## 14. Build and packaging contract

The facade is part of the public EventBus include tree and is consumed through the canonical EventBus target:

- build target: `GPlatformLevel1EventBus`;
- canonical alias: `GPlatform::Level1::EventBus`;
- public include root: `Levels/Level_1_Foundation/EventBus/include`;
- installed include spelling: `GPlatform/Events/EventPersistenceStore.hpp`;
- language requirement: C++20.

The owning CMake target must continue to publish the canonical include root and the dependencies required by its public interface. The header must not introduce an undeclared dependency or require consumers to include a repository-root shadow directory.

A documentation-only addition does not require a production source-list change. If a future implementation source or test is added, register it with the owning EventBus CMake files and verify installation/export behavior.

## 15. Operational invariants

The following invariants are non-negotiable:

1. One physical journal implementation: `EventJournal`.
2. One authoritative journal sequence allocator: `EventJournal`.
3. One owner of the process lock and file format: `EventJournal`.
4. Opaque type/payload storage: no domain interpretation in the facade.
5. No false durability claim: only `Committed` is success.
6. No assumption that false proves no bytes were written.
7. No conflation of journal sequence with EventId or consumer checkpoint.
8. No assumption that replay equals delivery or acknowledgement.
9. No callback reference may outlive its invocation.
10. No silent repair of complete-record corruption.
11. No unbounded in-memory journal materialization during replay.
12. No higher-level dependency from Level 1.
13. No hidden worker, retry loop, or background lifecycle in the facade.
14. No credentials or sensitive payload bytes in diagnostics.
15. No duplicate implementation of Outbox, checkpoint, audit, or dead-letter semantics.

## 16. Definition of done

The EventPersistenceStore contract is complete when:

- its public header remains minimal, self-contained, and stable;
- its implementation delegates to EventJournal without duplicating persistence mechanics;
- append success, failure, and uncertainty are documented honestly;
- replay order, callback lifetime, early-stop behavior, and locking are explicit;
- sequence identity is clearly separated from event and consumer identities;
- construction, process locking, recovery, and shutdown semantics are understood by callers;
- focused unit/contract/failure/concurrency tests prove the facade behavior;
- CMake installation exports the header through the owning EventBus target;
- no higher-level ownership or dependency boundary is violated.

**Architectural summary:** `EventPersistenceStore` should be a deliberately small doorway into durable event records. Its quality comes from a precise and honest contract over `EventJournal`, not from accumulating more storage responsibilities. The journal owns the bytes and their integrity; the facade owns the narrow public promise; specialized EventBus stores own their distinct state machines; and consumers remain responsible for the meaning and consequences of the events they persist.
