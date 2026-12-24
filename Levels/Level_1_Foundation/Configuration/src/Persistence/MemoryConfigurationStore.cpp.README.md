# MemoryConfigurationStore — Architecture and Engineering Contract

> **Document type:** normative design contract for the implementation unit  
> **Implementation:** `src/Persistence/MemoryConfigurationStore.cpp`  
> **Public contract:** `include/GPlatform/Configuration/ConfigurationStore.hpp`  
> **Module:** Level 1 — Foundation / Configuration  
> **Status:** target specification, not a claim that every requirement below is implemented  
> **Scope:** the in-process, volatile implementation of `ConfigurationStore`

This document defines what `MemoryConfigurationStore` is required to be, how it must behave, where its responsibility ends, and how its guarantees must be proven. It deliberately distinguishes the observed implementation from the target contract. A requirement appearing here is not evidence that the code already satisfies it.

---

## 1. Purpose and architectural position

`MemoryConfigurationStore` is the volatile, process-local implementation of the Configuration persistence port. It owns one current `ConfigurationSnapshot` in memory and provides synchronized whole-snapshot load and save operations through the public `ConfigurationStore` interface.

Its primary purposes are:

- provide deterministic, fast storage for tests and short-lived application/service lifetimes;
- allow `ConfigurationService`, `ConfigurationProfileStore`, migrations, and other approved Configuration components to use the same persistence abstraction without depending on a filesystem;
- provide an isolated backing store per factory-created instance;
- preserve the complete snapshot contract, including revision, typed values, format version, active profile, source provenance, and secret metadata;
- make concurrency and conflict behavior explicit rather than relying on callers to coordinate unsafely.

It is **not** a durable database, a file-store substitute, a backup repository, a cross-process cache, a synchronization service, or a security boundary for exposing decrypted configuration to untrusted code.

### 1.1 Dependency direction

The dependency direction must remain:

```text
Application / Editor / Runtime host
              |
              v
      ConfigurationService
              |
              v
       ConfigurationStore
          /          \
         v            v
MemoryConfiguration  FileConfiguration
Store                Store
         |
         v
 ConfigurationSnapshot
         |
         v
 ConfigurationValue
```

The store implements the port; it must not depend on the service, profile manager, resolver, UI, editor, runtime, EventBus, or platform-specific persistence backends. Higher-level components may depend on the abstraction and select the memory implementation through the factory.

The store must not duplicate schema validation, authorization, profile resolution, default-value selection, migration policy, audit policy, or event publication. Those responsibilities remain with their owning Configuration components.

### 1.2 Public construction boundary

The supported construction entry point is:

```cpp
std::shared_ptr<ConfigurationStore> CreateMemoryConfigurationStore();
```

The concrete implementation type should remain private to the translation unit unless a separately reviewed public API change establishes a compelling need. Consumers should program against `ConfigurationStore`, not down-cast to an implementation class.

Each factory call must create a new, independent store instance. Two stores must never share a hidden process-global snapshot.

---

## 2. Snapshot semantics

The unit stores a complete `ConfigurationSnapshot`, not a map of loosely typed key/value pairs. The following fields are part of the observable state and must survive a successful save/load round trip:

| Field | Required behavior |
|---|---|
| `revision` | Preserve exactly; use for optimistic concurrency and stale-write protection. |
| `values` | Preserve every supported `ConfigurationValue` type and nested object/array structure. |
| `format_version` | Preserve exactly; migration decisions belong to the service. |
| `active_profile` | Preserve exactly, including the empty value. |
| `value_sources` | Preserve source/provenance metadata without deriving or rewriting it. |
| `secret_keys` | Preserve the declared secret-key metadata exactly. |
| `secret_rotation_required` | Preserve the service/store lifecycle signal exactly. |
| `integrity_upgrade_required` | Preserve the legacy-integrity upgrade signal exactly. |
| `authentication_upgrade_required` | Preserve the authentication-upgrade signal exactly. |

The store must not silently discard metadata because it is not needed by the memory backend. A memory store is an implementation of the same snapshot contract, not a reduced snapshot format.

### 2.1 Value fidelity

The supported value model is the public `ConfigurationValue` variant: null, boolean, signed 64-bit integer, finite floating-point value, string, array, and ordered object.

The store must preserve:

- the exact alternative/type of every value (for example, integer must not become floating point);
- empty strings, empty arrays, empty objects, and explicit null values;
- nested values and object keys;
- string bytes without normalization or locale-dependent conversion;
- deterministic equality and copy semantics as provided by `ConfigurationValue`.

The store must not parse, serialize, canonicalize, normalize, validate, or reinterpret values. Validation belongs to `ConfigurationSchema` / `ConfigurationValidator`; representation conversion belongs to the serializer/deserializer.

### 2.2 Snapshot ownership and copy isolation

`Load()` must return a value snapshot that is independent of the store's internal object. Mutating the returned snapshot after `Load()` must never mutate the store implicitly.

`Save()` must capture the caller's snapshot as one coherent value. After `Save()` returns, subsequent caller-side changes to the original object must not affect the stored state.

The implementation must not return references, pointers, iterators, spans, or views into internal mutable storage. No reference to `snapshot_` may escape the synchronization boundary.

If copying or allocation fails, the operation must return a typed failure where the project's error/result contract permits it, and the previously committed snapshot must remain unchanged. The implementation must not expose a partially copied or partially replaced state.

---

## 3. Load contract

A successful `Load()` returns the most recently committed complete snapshot for this store instance.

The behavior of a newly created store must be explicit and stable. The intended initial state is a default-constructed `ConfigurationSnapshot` (revision zero, format version one, empty values and metadata), unless a future public factory/configuration contract explicitly defines another initial state. The store must not fabricate application defaults; schema defaults are owned by `ConfigurationSchema` and resolved by the service.

A load operation must:

1. acquire the instance's synchronization primitive;
2. obtain a coherent copy of the complete committed snapshot;
3. release synchronization before returning;
4. return the copy through `ConfigurationResult<ConfigurationSnapshot>`.

A load must not mutate revision, format version, profile state, provenance, secret metadata, or upgrade flags.

### 3.1 Recovery-report behavior

The base `ConfigurationStore::LoadWithReport()` currently provides a generic report by calling `Load()` and identifying the source as `store`. The memory store has no independent primary/backup candidates and should not invent recovery candidates.

Unless the abstraction later defines a memory-specific diagnostic need, inheriting the base implementation is appropriate. If it is overridden, it must retain the same semantic truth: one volatile in-memory candidate, no disk recovery, and no claim of durable recovery.

---

## 4. Save contract and revision policy

`Save(const ConfigurationSnapshot&)` replaces the store's complete logical snapshot. It is not a patch operation and must not merge maps, resolve profile conflicts, or apply schema rules.

The revision is the optimistic-concurrency token. The required target policy is:

1. A snapshot with a revision lower than the currently committed revision must be rejected with `ConfigurationErrorCode::Conflict`.
2. A snapshot with a revision greater than the current revision may replace the current snapshot atomically.
3. A snapshot with the same revision and logically identical content may be treated as an idempotent success.
4. A snapshot with the same revision but different logical content must be rejected as a conflict. Equal revision must never authorize silent last-writer-wins replacement.
5. Revision overflow must not be handled by arithmetic inside this store; the service owns revision advancement and must reject overflow before issuing a save.
6. The store must not increment or rewrite the caller's revision.

“Logical content” for same-revision comparison includes every persisted snapshot field that defines observable state. Transient internal synchronization data is not part of the snapshot and must not participate.

The store must not attempt an automatic merge. A merge requires schema, ownership, validation, and conflict-resolution policy that this low-level persistence implementation does not possess. The caller/service must explicitly reload, reconcile, validate, advance the revision, and retry.

### 4.1 Atomic in-memory commit

A save must behave as one atomic state transition from the previous complete snapshot to the new complete snapshot. A reader must observe either the old committed snapshot or the new committed snapshot, never a mixture.

The implementation should prepare/copy the candidate before replacing the committed state, then perform the final replacement while holding the instance synchronization primitive. If preparation fails, the old state remains available.

The store must return success only after the replacement is committed and visible to subsequent operations on the same instance.

### 4.2 No implicit persistence

A successful save means only that the in-memory instance accepted the snapshot. It does not mean:

- bytes were written to disk;
- data survived process termination, application restart, device reboot, or power loss;
- another process or another store instance can see the snapshot;
- a backup was created;
- an audit record was durably committed;
- a cryptographic integrity tag was generated.

Callers requiring durability must use the file-backed implementation and its explicitly configured security/durability providers.

---

## 5. Concurrency and isolation

The implementation must be thread-safe for concurrent `Load()` and `Save()` calls on the same instance.

### 5.1 Instance-scoped synchronization

Synchronization must be owned by the store instance. Independent memory-store instances must be able to make progress independently; a process-global mutex is not an acceptable substitute for per-instance coordination.

A mutex is a suitable baseline because operations are short and the contract does not require lock-free reads. A future alternative (such as a shared mutex or immutable shared snapshot) must preserve the same observable semantics and be justified by measurement.

### 5.2 Linearizability

Operations on one instance must have a coherent serial order consistent with their invocation/completion intervals:

- each successful save has one commit point;
- each successful load observes one complete state at a point during its operation;
- no load observes partially assigned fields;
- a stale-save decision is made against the state protected by the same synchronization protocol used for the commit.

Revision comparison and commit must not be separated by an unlocked interval. Otherwise two concurrent writers could both validate against an obsolete revision and silently overwrite one another.

### 5.3 Reentrancy and lock discipline

The store must not invoke user callbacks, event publishers, logging sinks, schema validators, or arbitrary external code while holding its internal mutex. The current abstraction does not require callbacks, and future additions must not introduce them casually.

Lock acquisition and release must be exception-safe. No public operation may leak a lock or leave the instance permanently unusable after an error.

### 5.4 Scope of isolation

The mutex protects only one object in one process. It does not coordinate:

- two calls to `CreateMemoryConfigurationStore()`;
- two different processes;
- a memory store and a file store;
- multiple devices;
- multiple tenants unless the host creates and owns separate service/store instances.

If two services share the same `shared_ptr<ConfigurationStore>`, they share the same volatile snapshot and revision history. The host must decide deliberately whether that shared ownership is intended.

---

## 6. Confidentiality and secret-value handling

A memory store is not encrypted storage. It holds the in-memory `ConfigurationSnapshot` supplied by the service. Secret values may therefore exist in ordinary process memory while the snapshot is resident.

The store must:

- never log values, serialized snapshots, plaintext secrets, ciphertext, key material, or complete snapshots;
- never include secret contents in error messages or diagnostic reports;
- preserve `secret_keys` metadata exactly;
- avoid unnecessary copies of snapshots, especially copies containing secrets;
- avoid retaining redundant historical snapshots after a successful replacement;
- release owned memory on destruction;
- securely erase owned secret-bearing buffers before releasing/replacing them where the underlying representation and platform make a defensible best-effort erase possible.

Secure erasure must be implemented with a non-optimizable primitive appropriate to the supported compiler/platform. A normal `std::string::clear()`, assignment, or destructor alone must not be described as guaranteed cryptographic wiping. Because snapshots and values are copyable, this store cannot guarantee erasure of every copy held by callers, the allocator, or the runtime. The service remains responsible for minimizing secret lifetime and wiping its own temporary snapshots.

The memory store must not call `ConfigurationSecretProtector` or `ConfigurationAuthenticator` to imitate file-store behavior. Encryption at rest and authenticated persistence are not meaningful guarantees for a volatile in-process object.

### 6.1 Production-mode restriction

The current `ConfigurationService::EnableProductionMode()` gate requires a trusted authenticated configuration store and an authenticated backup repository. The memory store's default capability answers are `false` for both `RequiresAuthenticatedIntegrity()` and `SupportsAuthenticatedIntegrity()`, and it is not created through the trusted authenticated file-store capability path.

Therefore a memory store must not be accepted as the production durable configuration store. It may be used for isolated tests, transient sessions, previews, or explicitly non-production workflows. A caller must not bypass the production gate by wrapping the memory store or by claiming that volatile memory is equivalent to authenticated persistence.

---

## 7. Error behavior

The implementation must use the existing `ConfigurationResult` / `ConfigurationError` contract. It must not throw routine operational failures across the public store boundary where a typed result can be returned.

| Condition | Expected result |
|---|---|
| Load of a valid instance | Success with a coherent snapshot copy. |
| Save of a newer revision | Success after atomic in-memory replacement. |
| Save of an older revision | `Conflict`; current snapshot unchanged. |
| Save of same revision and same logical state | Idempotent success, if this policy is implemented. |
| Save of same revision and different logical state | `Conflict`; current snapshot unchanged. |
| Invalid caller argument (if a future contract introduces one) | `InvalidArgument`; no state change. |
| Allocation/copy failure | Typed failure where recoverable; no partial state change. |
| Unexpected internal failure | Safe generic failure; no secret-bearing details. |

The implementation must not silently convert failures into an empty snapshot or success. Error messages should be stable enough for diagnostics but must not be used as machine-readable error codes.

---

## 8. Lifecycle and resource management

The store has a simple lifecycle:

1. **Construction:** create an empty, independent volatile state; do not perform filesystem or platform operations.
2. **Use:** accept synchronized load/save operations.
3. **Replacement:** release or securely clear the old owned snapshot as required, then retain the new committed snapshot.
4. **Destruction:** release synchronization resources and owned snapshot memory; make no persistence claim.

The class must be safely destructible through `std::shared_ptr<ConfigurationStore>`. The virtual base destructor already defines the polymorphic lifetime boundary.

There is no reset, clear, snapshot-history, transaction, or persistence API in the current public factory contract. Such features must not be added as hidden implementation-only behavior. If a reset/test seam is ever required, it must be narrowly scoped and designed so production consumers cannot accidentally erase shared state.

---

## 9. Relationship to adjacent Configuration components

| Component | Relationship and boundary |
|---|---|
| `ConfigurationStore.hpp` | Defines the persistence port and factory declarations. This implementation must satisfy its virtual contract without changing public semantics. |
| `ConfigurationSnapshot.hpp` | Defines the complete value object retained by the store. All fields must round-trip unchanged. |
| `ConfigurationValue.hpp` | Defines typed values. The memory store preserves them and does not interpret them. |
| `ConfigurationResult.hpp` / `ConfigurationError.hpp` | Defines typed success/failure transport. |
| `ConfigurationService` | Owns schema validation, revision advancement, authorization, production policy, audit, migrations, event publication, and secret lifecycle. |
| `ConfigurationSerializer` / `ConfigurationDeserializer` | Own encoded file representation and compatibility parsing. The memory store should not serialize its snapshot. |
| `FileConfigurationStore` | Provides filesystem persistence, backups/recovery candidate handling, path protections, and optional authenticated integrity. It is the relevant alternative when durability is required. |
| `ConfigurationSecretProtector` | Protects secrets for supported persistent storage providers; it is not an in-memory encryption layer. |
| `ConfigurationAuthenticator` / authenticated-store capability | Establishes the trusted authenticated file-store path required by production mode. The memory store must not forge this capability. |
| `ConfigurationProfileStore` | May use the memory store as a backing provider for ephemeral profile state; profile validation and semantics remain in the profile component. |
| `ConfigurationBackupRepository` / `ConfigurationRecovery` | Own backup history and recovery workflows. A memory store must not pretend to provide either. |
| `ConfigurationDiagnostics` / audit components | Own service-level diagnostics and security audit. The memory store must not duplicate them or leak values. |
| EventBus adapters / Watchers | Publication and observer dispatch belong above the store. Store methods must remain a storage boundary. |

### 9.1 Service ownership is not optional

The store is a trusted persistence boundary. A raw store instance or a raw `Load()` result containing decrypted values must not be exposed to extensions, plugins, or callers that have not passed the owning service's authorization policy. The memory implementation does not add authorization merely because it is private to a translation unit.

---

## 10. Build and packaging contract

The module CMake target must compile this translation unit exactly once as part of `GPlatformConfiguration`:

```cmake
src/Persistence/MemoryConfigurationStore.cpp
```

The implementation must:

- include the public header through the installed include path (`GPlatform/Configuration/ConfigurationStore.hpp`);
- remain C++20-compatible with the module target;
- avoid platform-specific APIs and platform-specific link dependencies;
- keep private implementation details in the translation unit;
- avoid adding private implementation headers to the installed public include tree;
- remain compatible with the module's exported `GPlatform::Configuration` target.

The adjacent `FileConfigurationStore` platform backends and secret-protection libraries must not become dependencies of the memory implementation.

A documentation file named `MemoryConfigurationStore.cpp.README.md` is not a CMake source and must not be added to the library source list.

---

## 11. Required verification

Tests must prove the store's observable contract. Merely compiling the source or finding a test that happens to construct a memory store is not sufficient evidence for every property below.

### 11.1 Dedicated unit tests

Add a focused active test target/source (or an explicitly named test suite in the current unit target) for the memory store. Cover:

- factory returns a non-null `ConfigurationStore`;
- two factory calls create isolated initial states;
- initial snapshot contract;
- load of initial and saved snapshots;
- complete round-trip of every `ConfigurationSnapshot` field;
- preservation of every `ConfigurationValue` alternative, nested arrays, nested objects, empty values, and null;
- load copy isolation (mutating a loaded copy does not mutate storage);
- save input isolation (mutating the caller's object after save does not mutate storage);
- replacement by a higher revision;
- rejection of a lower revision without changing stored state;
- same-revision identical-save behavior;
- same-revision/different-content conflict;
- no implicit revision increment;
- base `LoadWithReport()` behavior, if inherited;
- no authenticated-integrity capability claim;
- safe result/error behavior for supported injected failures, if a test seam is introduced.

### 11.2 Concurrency tests

Use barriers/latches rather than timing assumptions. Verify:

- concurrent readers always receive internally consistent complete snapshots;
- concurrent writers cannot both commit conflicting content at the same revision;
- stale revision checks and commit are one synchronized operation;
- a load racing with save observes either the old or new complete snapshot;
- independent instances do not share data or require a process-global serialization lock;
- high-contention repeated load/save cycles complete without deadlock or data races.

Run ThreadSanitizer where supported by the project's test environment. A source-level mutex inspection is not a substitute for runtime concurrency tests.

### 11.3 Service integration tests

Verify the memory store through the modern public APIs:

- `ConfigurationService` load/save and revision lifecycle;
- failed service save leaves the service's published snapshot and store state consistent;
- migration from an older `format_version` through the service, including the expected revision and upgrade flags;
- profile-store operations when backed by memory storage;
- two services sharing one store observe the documented shared-state behavior;
- two services using separate stores remain isolated;
- production mode rejects the memory store as an authenticated durable store.

### 11.4 Secret-lifetime tests

Where the project has a defensible test seam for owned buffers, verify best-effort clearing on replacement and destruction. Also verify that no value or secret appears in errors, logs, audit records, or diagnostic output. Do not claim that all copies in process memory are erased; the C++ object/copy model does not permit that guarantee from this class alone.

### 11.5 Test inventory discipline

Every new test source must be classified in `Tests/TEST_MATRIX.md` and registered in `Tests/CMakeLists.txt` in the same change. Archived legacy tests are historical evidence only and must not be counted as active coverage. A CTest registration is not proof that a test ran; reports must identify the actual command, platform, and observed result.

---

## 12. Acceptance criteria

The implementation is ready only when all applicable criteria are demonstrated:

1. It implements the public `ConfigurationStore` contract without leaking its concrete type.
2. Each factory-created instance owns independent volatile state.
3. All snapshot fields and typed values round-trip exactly.
4. Loads return isolated copies; saves replace state atomically.
5. Revision checks are synchronized with commit and reject stale and same-revision divergent writes.
6. Concurrent operations are linearizable and free of data races.
7. Routine failures use typed results and leave the previous committed snapshot intact.
8. Secret values are never logged or exposed through diagnostics; owned secret-bearing memory is minimized and cleared on a best-effort basis.
9. The implementation does not claim encryption, authentication, durability, backup, recovery, or cross-process coordination.
10. Production-mode authenticated-store requirements cannot be bypassed by the memory implementation.
11. Dedicated unit, concurrency, service-integration, and relevant secret-lifetime tests are active and actually executed.
12. CMake/package integration remains platform-neutral and does not pull file-store-only dependencies into this implementation.

---

## 13. Explicit non-goals

Do not turn this implementation into:

- a filesystem-backed cache or temporary-file store;
- a database, journal, append-only log, or backup manager;
- a cross-process shared-memory protocol;
- a distributed configuration or synchronization service;
- an authorization, identity, RBAC, or audit provider;
- a schema validator, resolver, profile manager, or migration engine;
- a serializer/deserializer;
- a secret vault or cryptographic provider;
- a source of application defaults;
- a generic object cache with unrelated eviction policies.

Any requirement outside the above boundary must be assigned to its owning component or introduced through a separately reviewed abstraction.

---

## 14. Current source inspection — baseline, not target

The inspected `main` implementation at the time this document was prepared is intentionally much smaller than the contract above:

- the concrete `MemoryStore` is private to the translation unit;
- it owns one `std::mutex` and one `ConfigurationSnapshot`;
- `Load()` locks and returns a copy of the current snapshot;
- `Save()` locks, rejects a strictly lower revision with `Conflict`, and otherwise assigns the supplied snapshot;
- the factory returns a new `std::shared_ptr<ConfigurationStore>`;
- it does not override `LoadWithReport()` or the authenticated-integrity capability methods;
- the module CMake target includes `src/Persistence/MemoryConfigurationStore.cpp`.

The inspected implementation does **not** itself establish the stronger target guarantees in this document. In particular, equal-revision divergent content is currently accepted by the simple revision comparison; no dedicated memory-store test source appears in the active test matrix; no memory-store-specific failure injection, explicit secure-erasure protocol, or independent recovery model is defined here. Existing service tests use the factory as a backing store in profile, migration, lifecycle, and failure scenarios, but those uses must not be misreported as complete standalone verification of every memory-store contract.

This section is a point-in-time source observation. Update it when the implementation changes. Do not remove the distinction between current evidence and target requirements.

---

## 15. Change-control rules

Any change to this file must preserve the public `ConfigurationStore` contract and the boundaries described above.

Before changing revision behavior, add tests for stale writes, equal-revision idempotence, equal-revision divergence, and concurrent writers. Before changing synchronization, prove linearizability and run race detection where available. Before changing snapshot handling, prove full-field round-trip and copy isolation. Before adding a new capability method, define whether it is truthful for volatile storage and prove that it cannot be used to bypass production policy. Before adding secret wiping, document the exact buffers owned and the limits of the guarantee.

Do not introduce file I/O, platform APIs, cryptography, logging, callbacks, or service-level policy into this translation unit without a separate architectural decision.

**Documentation rule:** describe desired behavior as a requirement; describe implemented behavior only when source inspection supports it; describe tested behavior only when an executable test was actually run and its result observed.
