# GraphAudit.cpp — Production Architecture, Behavioral and Verification Specification

> **Document type:** normative implementation specification for a source translation unit  
> **Target source:** `Levels/Level_1_Foundation/DependencyGraph/Subsystems/src/GraphAudit.cpp`  
> **Public contract:** `Subsystems/include/GPlatform/DependencyGraph/GraphAudit.hpp`  
> **System:** Level 1 Foundation — DependencyGraph  
> **Status:** target-state specification. Requirements below describe what the component is required to become; they are not claims that the current implementation already satisfies them.

---

## 1. Mission and responsibility boundary

`GraphAudit.cpp` must implement the authoritative in-process audit-trail behavior for DependencyGraph graph-state transitions. It turns a successfully committed graph event into a durable, ordered, attributable, inspectable record that can be verified and restored without reconstructing history from the current graph.

The component must answer, for every recorded transition:

- **What happened?** The operation, affected graph snapshot, prior snapshot, revision, context change, source provenance, and exact node/edge change sets.
- **Who initiated or authorized it?** A stable principal identity obtained from the platform authorization boundary, with the distinction between the initiating actor and an approver preserved when those are different people.
- **Under which decision?** The approval/denial/override outcome and a stable reference to the applicable policy or authorization decision.
- **In what order?** A monotonic sequence within a well-defined audit stream, with an explicit event identity and commit ordering rule.
- **Can the record be trusted?** Structural validation, canonical integrity calculation, chain continuity, and—where the deployment requires adversarial tamper evidence—cryptographic authentication anchored outside the writable audit file.
- **Can it be recovered?** A versioned format, bounded parser, crash-consistent persistence protocol, and deterministic recovery behavior.

GraphAudit is an accountability and history component. It is not the graph validator, dependency analyzer, snapshot repository, identity provider, authorization authority, event broker, or a replacement for a platform-wide security log.

### 1.1 Explicit non-goals

This translation unit must not:
- mutate graph nodes, edges, context, or snapshots;
- decide whether a dependency is valid or whether a cycle exists;
- infer or fabricate an actor identity;
- grant permissions based on a caller-supplied string;
- treat a non-cryptographic checksum as proof against a malicious editor;
- silently discard audit failures after a successful graph commit;
- introduce dependencies on Editor, Player, Renderer, Cooker, UI, or any higher-level system;
- own snapshot retention or silently prune audit history when snapshots are pruned.

## 2. Architectural placement and ownership

The component belongs to the DependencyGraph core in Level 1 Foundation. It may depend on graph-domain value types and event/provenance contracts defined in the same component. It must not depend on the Subsystems lifecycle library merely to record graph history.

Responsibilities must remain separated:

| Component | Owns |
|---|---|
| `Graph` / `SnapshotStore` / transaction | Valid graph state, revision conflict checks, commit boundary and snapshot identity |
| `GraphEvent` | Immutable description of a committed transition |
| `GraphEventBus` | In-process event delivery and subscriber lifecycle |
| `SourceReference` / `SourceTrustPolicy` | Source identity, provenance, trust and source-policy decisions |
| Authorization authority | Authenticated principal and permission decision |
| `GraphAuditTrail` | Audit record construction, ordering, canonical integrity, verification, stream serialization and restoration |
| `SnapshotRepository` | Snapshot persistence, snapshot lookup and snapshot retention |
| Higher-level adapters | Translate their own domain activity into graph transactions/events without moving their domain logic into Foundation |

A graph snapshot and an audit stream are separate artifacts. A snapshot answers “what is the graph state?”; an audit stream answers “which accepted transitions produced the state?”. A snapshot fingerprint is not an audit-chain hash, and neither may be substituted for the other.

## 3. Event-to-audit contract

### 3.1 Record only defined outcomes

A normal graph-commit audit record may be appended only after the transaction has passed graph validation and its commit has been accepted by SnapshotStore. A rejected or rolled-back transaction must never be represented as a successful commit.

Approval is a separate decision from mutation. The implementation must preserve:
- the initiating principal;
- the approving principal, if approval is a distinct action;
- the operation kind;
- the decision outcome;
- the event/transaction correlation identity;
- the policy/decision reference needed to explain why the operation was allowed.

A single Boolean `approved` may be retained for source compatibility, but it must not be the only representation once the domain distinguishes pending, approved, rejected, waived, revoked, or not-required outcomes. New semantics require an explicit versioned field or enum.

### 3.2 Event identity and idempotency

Every auditable event must have a stable event identity that is distinct from:
- `sequence`, which is the position in one audit stream;
- `revision`, which is the graph revision;
- `snapshot_id`, which identifies a graph snapshot;
- `previous_snapshot_id`, which identifies the predecessor snapshot.

Delivery retries must be idempotent. Replaying the same committed event identity into the same stream must not append a second logical record. Reuse of an event identity with different canonical content must be rejected as an integrity/conflict error, not treated as a harmless duplicate.

If the existing `GraphEvent` does not carry a stable event ID or transaction correlation ID with the required uniqueness scope, that is a prerequisite contract gap to resolve at the event/commit boundary. GraphAudit must not invent an unstable identity from memory addresses, current time alone, or sequence position.

### 3.3 Complete change description

An entry must preserve, where supplied by the authoritative event:
- changed/added/updated node identifiers as distinct semantic categories where the event model can distinguish them;
- removed node identifiers;
- changed/added/updated edge identifiers;
- removed edge identifiers;
- source-system identifiers and, where audit policy requires it, the source record/revision/fingerprint references;
- context changes or a stable context fingerprint;
- snapshot transition and graph revision;
- correlation and causation references.

Do not collapse “added” and “updated” if downstream review requires the distinction. Lists that are semantically sets must be canonicalized (sort and deduplicate) before hashing and serialization. Lists whose order is meaningful must preserve that order and document why.

### 3.4 Source provenance

The audit record must preserve enough provenance to trace the origin of accepted graph data. A system name alone is insufficient for investigations where multiple records or revisions from one system can contribute to a change. The richer provenance representation must be privacy-reviewed and versioned. Secrets, credentials, access tokens, private keys and unrelated personal data must never be copied into audit entries.

## 4. Actor identity, approval and authorization

The actor field is an identity claim, not arbitrary display text. It must be populated from a principal established by the platform authentication/authorization authority. A string parameter supplied by an untrusted caller is not, by itself, evidence of identity.

Required rules:

1. An empty, malformed, anonymous, or untrusted principal must be rejected for operations that require attribution.
2. The initiating actor and approver must remain separately identifiable when the workflow separates those roles.
3. Possession of `Modify` must not imply `Approve`; ingestion must not imply export; read must not imply write.
4. Approval must be evaluated against the applicable source-trust policy and permission authority at the operation boundary.
5. A revoked source or revoked principal must not be made acceptable merely because its data is already present in a serialized audit file.
6. Persisted audit entries are historical evidence of a prior decision; loading them must not re-authorize the old action or grant present-day permissions.
7. Policy changes must be attributable by policy identifier/version or immutable decision reference when that information is available.
8. Error messages and exported records must not leak secrets or data that the requesting principal is not allowed to read.

GraphAudit records authorization outcomes; it does not replace authorization checks in SnapshotStore, transaction commit, audit read, or export APIs.

## 5. Canonical integrity model

### 5.1 One canonical representation

The implementation must define a deterministic byte representation for every field covered by integrity protection. The representation must specify:
- format and algorithm identifier;
- field order;
- text encoding (UTF-8 with a defined invalid-sequence policy);
- integer width, signedness and byte order;
- Boolean encoding;
- null/optional-field encoding;
- list length encoding and ordering rules;
- domain separation between record hashes, stream roots and signatures;
- treatment of unknown extension fields.

Length-prefixing is acceptable when unambiguous and consistently implemented. Delimiter-based concatenation without escaping/lengths is not acceptable. Hashing must not depend on locale, stream formatting flags, platform endianness, compiler ABI, or the current process.

All semantically relevant fields must be covered. Adding a field that changes the meaning of an audit record requires a format/schema version change and inclusion in the canonical integrity representation.

### 5.2 Chained records

For record (i), the integrity value must bind:
- a domain/version tag;
- the canonical record payload;
- the previous record's integrity value;
- the stream identity and sequence number.

The first record must use a precisely specified genesis value. Verification must reject missing links, altered links, reordered records, duplicate sequence numbers, sequence gaps where gaps are forbidden, and payload changes.

A chain provides tamper evidence only relative to a trusted checkpoint/root. If an attacker can rewrite the entire file and recompute every unkeyed hash, a plain hash chain does not prove authenticity.

### 5.3 Algorithm security levels

The current source comment correctly distinguishes FNV-1a from a cryptographic signature. That distinction must remain explicit.

- A non-cryptographic checksum may be retained for fast accidental-corruption detection only.
- A cryptographic hash such as SHA-256 or another approved algorithm is required for collision-resistant integrity.
- HMAC or digital signatures are required when authenticity against an actor who can rewrite storage is in scope.
- Signing keys must be held by a separate key-management boundary; they must not be embedded in this translation unit or serialized beside the records they authenticate.
- Key IDs, rotation, revocation, verification-key retention, and algorithm migration must be defined.
- A signed checkpoint/root should be stored in a separately protected location or external trust service if whole-file rewrite is in the threat model.

Never describe a local FNV chain, an unkeyed hash chain, or a writable file as “immutable”, “tamper-proof”, or cryptographically authenticated.

## 6. Sequence, ordering and concurrency

The sequence number must be unique and strictly increasing within one stream. It must be assigned according to the authoritative graph commit order, not the order in which callers began transactions or event callbacks happened to execute.

Required behavior:
- concurrent commits produce a deterministic total order for the stream;
- sequence assignment and append are one serialized logical operation;
- failed appends do not consume a visible sequence unless the format explicitly records gaps;
- event replay is idempotent;
- independent streams have independent sequence spaces and stream IDs;
- sequence overflow is detected before wraparound;
- snapshot/revision monotonicity is checked within the same stream where the graph contract guarantees it;
- ordering across multiple processes requires a storage-level concurrency protocol, not merely a C++ mutex.

A mutex may protect the in-memory container. It cannot provide cross-process exclusion, crash durability, or transaction atomicity. Do not hold the audit mutex while invoking external callbacks, doing filesystem I/O, waiting on network services, or performing unbounded cryptographic/key-management operations.

Read APIs must return owned immutable copies or immutable snapshots. No pointer, iterator, reference, or view into mutable internal storage may escape beyond the lock's lifetime.

## 7. Commit consistency and crash recovery

The strongest required guarantee is that a successful graph commit cannot become permanently invisible to the audit history.

The design must choose and implement one explicit consistency strategy:

### Strategy A — Atomic shared transaction

When graph state and audit data share a transactional persistence boundary, commit both in one atomic transaction. Success is reported only when both are committed.

### Strategy B — Durable outbox / write-ahead journal

When the graph snapshot store and audit store cannot share a transaction:
1. persist a commit intent/outbox record with a stable event identity as part of the graph commit boundary;
2. make the committed graph revision recoverable;
3. append the corresponding audit entry idempotently;
4. mark the outbox item complete only after the audit append is durable;
5. replay incomplete items on startup;
6. detect conflicting replays and preserve enough diagnostics for operator recovery.

The implementation must define whether commit is blocked until audit durability or whether the API returns a distinct “committed, audit pending” state. It must never return an ordinary full-success result while silently losing the audit record.

Crash windows to cover include:
- before graph commit;
- after graph commit but before outbox persistence (which must be impossible under the selected atomic boundary);
- after outbox persistence but before audit append;
- during partial audit write;
- after audit append but before outbox acknowledgement;
- during restart recovery and duplicate replay.

SnapshotRepository's snapshot file and its history log are not automatically an atomic audit transaction with GraphAuditTrail. The integration contract must explicitly explain how snapshot persistence, graph commit, GraphAudit append and recovery are coordinated.

## 8. Persistence format and parser requirements

### 8.1 Versioned envelope

The serialized stream must contain:
- stable magic bytes;
- explicit format version;
- stream identity;
- hash/signature algorithm identifiers;
- declared record count or a framing scheme that supports safe streaming;
- bounded record lengths;
- optional trusted checkpoint/signature metadata;
- explicit end-of-stream/trailer semantics.

A magic token alone is not a versioning strategy. A future reader must be able to distinguish unsupported format, unsupported algorithm, truncated data, invalid data and integrity failure.

### 8.2 Save contract

Saving must operate on one immutable, internally consistent snapshot of the trail. The records and the integrity result must refer to the exact same snapshot; do not copy entries and then verify a separately changing live trail.

The API must:
- return a typed error on invalid state, serialization failure, stream failure or resource failure;
- detect stream exceptions as well as failbit/badbit;
- write deterministic bytes for the same logical stream and format version;
- avoid holding the mutation lock during slow output;
- not claim filesystem atomicity or power-loss durability merely because an ostream write succeeded.

A filesystem persistence adapter must use a unique temporary file in the destination filesystem, write all bytes, flush, perform the platform's required durability operation when promised, close, atomically publish/rename, and clean up on every failure path. Directory durability and platform-specific replacement semantics must be documented. Concurrent writers need an explicit single-writer or compare-and-swap policy.

### 8.3 Load contract

Load must be transactional from the caller's perspective:
- parse into private temporary state;
- enforce all limits before allocation;
- validate field syntax and semantic invariants;
- verify the entire chain and any signatures/checkpoints;
- reject trailing garbage unless the format explicitly supports extensions;
- publish the restored trail only after every check succeeds.

A failed load must never expose a partially populated trail.

Limits must cover more than record count. Define configurable or fixed upper bounds for:
- total input bytes;
- per-record bytes;
- total string bytes;
- individual string length;
- entries per stream;
- items in each vector;
- aggregate vector items;
- nested/extension payload sizes;
- CPU/time budget for parsing and verification.

A million entries multiplied by a million strings per entry is not a safe bound. Arithmetic used for allocation and length checks must be overflow-safe.

The parser must distinguish malformed quoting/escaping, invalid UTF-8, integer overflow, unsupported version, excessive resources, truncated input, trailing bytes, chain mismatch and signature failure.

### 8.4 Schema migration

Every supported prior format needs a documented migration path and golden fixture. Migration must preserve original evidence and identify:
- source format version;
- destination format version;
- migration implementation/version;
- whether integrity values were preserved, revalidated, or re-signed;
- any information that cannot be represented in the destination schema.

Never silently reinterpret an old field or recalculate a chain in a way that erases evidence of historical tampering. Unknown critical fields must cause a safe rejection; forward-compatible optional extensions must be explicitly framed.

## 9. Read, verify, export and privacy

Read and export are separate permissions. Audit data may contain sensitive operational metadata and must not be treated as public merely because it is diagnostic.

- Audit reads require the platform's Read authorization.
- Export requires explicit Export authorization and applicable source/data classification policy.
- Redaction must be deterministic, policy-driven and visible in export metadata.
- Internal diagnostics must avoid printing full sensitive payloads.
- Access to the audit log itself should be auditable by a higher-level security audit facility where the threat model requires it.
- Retention and deletion must follow a declared policy, including legal hold and privacy requirements.
- Snapshot pruning must not silently delete audit evidence; retention coupling must be explicit and reviewable.
- Exported records must retain verifiable integrity metadata or clearly state that redaction invalidates the original record signature and provide a verifiable redaction envelope.

## 10. API and error semantics

The public API in `GraphAudit.hpp` is the compatibility boundary. Keep implementation details private to this translation unit unless a new public contract is deliberately approved.

The behavior of the public operations must be precise:

| Operation | Required behavior |
|---|---|
| `CreateGraphAuditTrail` | Creates a valid empty stream with a unique stable stream identity and explicit genesis policy. |
| `RecordGraphAudit` | Validates the trail/event/principal context, enforces idempotency and appends only a valid committed outcome. |
| `Entries` | Returns an owned immutable snapshot in sequence order. |
| `Verify` | Verifies one consistent snapshot and provides/permits detailed failure diagnostics. |
| `Save` | Serializes one consistent verified snapshot and reports all output failures. |
| `Load` | Returns a fully validated trail or a typed failure; never a partial object. |

Null trail behavior must be documented. A null optional trail must not silently hide a required audit failure. Empty actors, invalid event IDs, malformed snapshots, invalid sequence/revision relationships and unsupported actions must be rejected according to the contract.

Error categories should distinguish at least invalid input, invalid state, permission denial, duplicate event, conflicting event identity, resource limit, unsupported format, corrupt data, integrity failure, I/O failure, concurrency conflict and recovery-required state. Preserve stable error codes for callers; do not force callers to parse human-readable messages.

Do not leak implementation exceptions through a Result-based public API. Catch exceptions at the boundary where the API promises Result, translate them to stable errors, and retain safe diagnostic context.

## 11. Resource management and performance

The implementation must remain bounded and predictable:
- no unbounded in-memory history without a declared retention/segmentation strategy;
- no repeated full-chain recomputation on every append if an incremental verified state can safely provide the same guarantee;
- no unbounded copies while holding the main mutation lock;
- no quadratic scans for duplicate event IDs at production scale;
- no allocation based on untrusted serialized lengths before checking limits;
- no silent integer wraparound;
- no uncontrolled log amplification from repeated invalid loads or callback failures.

For large histories, support a documented checkpoint/segment strategy. Checkpoints must bind the preceding segment and be externally anchored when adversarial tamper evidence is required. Compaction must preserve verifiability and must never discard the only copy of an uncheckpointed audit segment.

Performance benchmarks should report append throughput, verification throughput, serialization/deserialization throughput, peak memory and scaling with history length. Performance targets must be measured, not invented in documentation.

## 12. Required verification suite

Tests must exercise the actual implementation and use deterministic fixtures. Assertions must remain enabled in test builds.

### 12.1 Unit and semantic tests
- empty trail and genesis state;
- one record and long ordered streams;
- commit, approval, rejection and recovery action distinctions;
- every event field and every change category;
- source provenance aggregation, canonical sorting and duplicate elimination;
- invalid/empty actor and event identity;
- stable event replay and conflicting replay;
- sequence overflow and invalid revision/snapshot transitions;
- returned Entries snapshots cannot mutate internal state;
- tampering with every integrity-covered field is detected.

### 12.2 Canonicalization and integrity tests
- same logical record produces identical bytes on supported platforms;
- field-boundary ambiguity and delimiter/quote edge cases;
- Unicode and invalid UTF-8 policy;
- reordered set-like vectors canonicalize identically;
- semantically ordered vectors preserve order;
- previous-hash mutation, record reordering, deletion, insertion and truncation;
- checksum-only mode is explicitly not treated as cryptographic authentication;
- HMAC/signature verification, wrong key, unknown key ID, key rotation and revoked key where that mode is implemented.

### 12.3 Serialization and adversarial parser tests
- round trip for empty, single, multi-record and large valid streams;
- every supported historical format fixture;
- bad magic, unsupported version and unsupported algorithm;
- truncation at every field boundary;
- malformed quoted strings and escape sequences;
- trailing garbage and unsupported extensions;
- oversized record count, vector count, string, aggregate bytes and arithmetic-overflow inputs;
- stream failbit, badbit and exception-enabled streams;
- load failure never publishes partial state;
- deterministic serialization independent of locale and stream flags.

### 12.4 Concurrency and stress tests
- simultaneous append from many threads;
- append racing with Entries, Verify and Save;
- duplicate event delivery racing with append;
- deterministic unique sequence allocation;
- no deadlocks, data races or escaped mutable references;
- bounded memory and predictable latency under sustained load;
- cross-process writer conflict tests if multi-process persistence is supported.

### 12.5 Integration and failure-recovery tests
- real SnapshotStore commit produces exactly one audit record;
- failed graph validation produces no successful-commit record;
- audit storage failure follows the documented commit policy;
- crash/restart at every persistence boundary;
- outbox replay after crash and duplicate acknowledgement;
- snapshot/audit revision consistency after recovery;
- snapshot pruning does not silently destroy required audit evidence;
- export redaction and permission enforcement;
- clean install consumer can include and link the public API.

### 12.6 Security tests
- spoofed actor, missing authority, privilege escalation and approval separation;
- revoked source/principal behavior;
- tampered file and whole-file rewrite threat model;
- malicious length fields, integer overflow and parser resource exhaustion;
- secret leakage through errors, logs and export;
- unauthorized read/export;
- signature/key lifecycle failures where cryptographic mode is enabled.

A test file's existence is not proof of coverage. Report each test category as implemented, executed, and passed only when the corresponding command and result have actually been observed.

## 13. Build, packaging and source integration

The source must remain part of the standalone `GPlatformDependencyGraphCore` target. It must not accidentally pull in `GPlatformSubsystems` lifecycle services or higher-level products.

Any API or dependency change must be checked against:
- the source list and public include paths in `Subsystems/CMakeLists.txt`;
- the Level 1 DependencyGraph install/export configuration;
- public-header self-containment and header-isolation tests;
- the installed consumer test;
- the umbrella `DependencyGraph.hpp` include;
- compiler warning settings and supported C++20 toolchains.

The public header and implementation must agree on exception guarantees, null behavior, error types, thread-safety and persistence semantics. Do not document a method as durable or cryptographically secure unless the linked implementation and tests prove it.

## 14. Observability and operational diagnostics

Verification and recovery failures must provide structured diagnostics containing a stable error code, stream ID, sequence or event ID when safe, failure category, and recovery guidance. Diagnostics must not dump sensitive record contents or key material.

Operators must be able to distinguish:
- valid stream;
- accidental corruption;
- chain discontinuity;
- unsupported format;
- incomplete recovery/outbox;
- missing or revoked verification key;
- permission denial;
- resource-limit rejection;
- I/O failure.

Metrics may include record count, append latency, verification latency, failed append count, recovery backlog and last verified checkpoint. Metrics are not substitutes for audit records and must not change audit ordering.

## 15. Acceptance criteria

GraphAudit.cpp is production-ready only when all of the following are true:

- [ ] One stable event identity and one well-defined stream identity exist.
- [ ] Every accepted graph transition is captured exactly once.
- [ ] Commit and audit durability have an explicit atomic/outbox recovery contract.
- [ ] Actor and approver identities come from a trusted authority and remain distinct.
- [ ] Change sets and provenance are complete, deterministic and versioned.
- [ ] Canonical serialization is stable across supported platforms.
- [ ] Integrity verification covers all semantically relevant fields.
- [ ] The security level of checksum/hash/HMAC/signature is stated accurately.
- [ ] Save and Load are bounded, transactional and failure-safe.
- [ ] Format migration preserves historical evidence.
- [ ] Thread safety and any multi-process writer policy are explicit and tested.
- [ ] Read/export authorization, redaction, retention and privacy are enforced.
- [ ] Recovery after crashes cannot silently lose or duplicate committed events.
- [ ] CMake, installed headers, exports and consumer tests remain correct.
- [ ] Unit, integration, concurrency, stress, failure-recovery and security results are based on real executed tests.

## 16. Current-source observations (not target-state guarantees)

The following are observations from the current `GraphAudit.cpp`, its public header, the graph event/snapshot contracts and the dedicated GraphAudit test source inspected for this specification. They are recorded to orient implementation work; they do not weaken the normative requirements above.

1. The current implementation builds a length-prefixed payload and computes a 64-bit FNV-1a chain value. The source comment explicitly limits it to accidental-corruption detection, not cryptographic signing.
2. The current entry model stores sequence, actor, action, current/previous snapshot IDs, revision, approval Boolean, source-system names, changed/removed node and edge IDs, and previous/current chain hashes.
3. The current append path derives the next sequence from the in-memory vector size, derives the action from the approval Boolean, and aggregates unique source-system names from the event.
4. The current stream format uses the `GPGAUD01` marker, quoted strings and count-prefixed vectors. The parser applies per-count limits, but production hardening must also impose aggregate byte/string/vector limits and explicit format-version semantics.
5. The current Save path obtains Entries and verifies the live trail in separate operations. Concurrent append can therefore make the serialized copy and the verification refer to different moments. The target design must verify and serialize one immutable snapshot.
6. The current stream API alone does not provide atomic file replacement, fsync durability, cross-process locking, or a transaction shared with SnapshotStore.
7. The current public entry model does not expose a separate event ID, stream ID, timestamp, initiating-vs-approving principal, policy decision reference or cryptographic signature metadata. Those are contract decisions to introduce compatibly where required.
8. The current GraphAudit test covers trust/permission examples, one committed event, one approved event, stream round-trip and a simple actor-text tamper case. It does not by itself prove crash consistency, concurrent Save/Append correctness, parser resource bounds, cross-process behavior, key management or adversarial tamper resistance.
9. The current GraphEventBus retries a throwing subscriber on a later dispatch attempt in memory. That behavior is not a durable audit outbox and must not be confused with one.
10. The current SnapshotRepository persists graph snapshots and a separate history log. Their existence does not prove atomic coordination with GraphAuditTrail.

These observations must be revisited against the exact main-branch revision whenever implementation changes. Do not turn an observed limitation into a permanent architectural constraint.

## 17. Implementation sequence

Recommended order to reach the target safely:

1. Freeze the event identity, stream identity, actor/approver and outcome contracts.
2. Define the versioned canonical record/envelope and explicit integrity security level.
3. Make append idempotent and sequence allocation commit-ordered.
4. Make Save/Verify operate on the same immutable snapshot; harden parser limits and transactional Load.
5. Add durable atomic/outbox integration with SnapshotStore and startup recovery.
6. Add authorization, export/redaction, retention and key-management integration.
7. Add migration fixtures and unit/parser/concurrency/integration/failure-recovery/security tests.
8. Validate packaging and installed consumer behavior; measure performance on reproducible workloads.

**Final architectural rule:** GraphAudit must be an accurate, bounded, recoverable and verifiable record of committed DependencyGraph history. It must never claim more integrity, durability, identity assurance or completeness than its actual storage protocol, authorization boundary and executed tests can demonstrate.
