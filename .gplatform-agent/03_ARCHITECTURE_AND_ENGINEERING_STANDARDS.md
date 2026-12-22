# GPlatform Architecture and Engineering Standards for the Agent

## 1. Architecture placement

- `Levels/` is the authoritative home for systems assigned to named levels.
- Every system has one clear owner. Avoid duplicate source-of-truth implementations.
- A level may depend on lower levels and explicitly permitted same-level systems only; verify the current domain ownership contract.
- Higher levels consume lower-level contracts; lower levels must not depend on higher-level application/UI layers.
- Keep public API, implementation, tests, build registration, packaging, and documentation synchronized.
- Do not move or rename a system based only on naming preference. Check consumers, build files, tests, and history.

## 2. C++ quality

- Follow the repository's current language standard, formatting, warnings, compiler support, and CMake conventions.
- Prefer RAII, value semantics, explicit ownership, narrow interfaces, and deterministic cleanup.
- Avoid raw owning pointers. Make lifetime and invalidation rules explicit.
- Use strong types for IDs, handles, units, states, and error domains where this prevents invalid combinations.
- Make error handling explicit; do not swallow failures or convert failure into success-shaped defaults.
- Avoid hidden global state and uncontrolled singletons.
- Public headers must be self-contained and install/package rules must include the actual public API.
- Avoid ABI/API changes without checking downstream consumers and compatibility policy.

## 3. Runtime and lifecycle

For systems with runtime ownership, define and test:
- initialization and dependency ordering;
- start/stop and idempotency expectations;
- cancellation and shutdown behavior;
- partial initialization rollback;
- restart/recovery semantics;
- ownership transfer and object lifetime;
- failure propagation and diagnostics.

A class or adapter is not integrated merely because it compiles. Trace the real caller and data path.

## 4. Concurrency

For concurrent systems:
- define thread-safety guarantees per public operation;
- identify lock ownership and lock ordering;
- never invoke arbitrary observers/callbacks while holding internal locks unless the contract explicitly requires and safely supports it;
- protect shared state and define shutdown races;
- use bounded queues/caches and explicit backpressure;
- test contention, cancellation, starvation, reentrancy, and shutdown;
- use sanitizers or race tools when the environment supports them, and state when unavailable.

## 5. Memory and resources

- Every allocation path must follow the owning memory/resource governance contract.
- Handles must defend against stale identity, generation reuse, and cross-registry confusion where applicable.
- Reservations and leases must not outlive the governor/owner they reference.
- Define alignment, overflow, failure, release, and fragmentation behavior.
- Test allocation failure, double release, stale handles, exhaustion, and recovery.
- Do not report leak freedom without an executed, relevant leak check.

## 6. Events and distributed delivery

Where applicable:
- distinguish event identity/idempotency from delivery-attempt metadata;
- define schema versioning, validation, size limits, privacy classification, and retention;
- persist outbox/retry state when durability is promised;
- define ACK identity, timeout, retry/backoff, duplicate handling, and replay barriers;
- make checkpoint, dead-letter, recovery, and peer restart semantics explicit;
- test crash windows, lost ACKs, duplicate delivery, reordering, and restart;
- do not call a transport reliable merely because an API has a retry option.

## 7. Configuration and persistence

Where applicable:
- use atomic replacement and unique temporary files;
- define snapshot versioning and migration behavior;
- handle concurrent writers and cross-process locking where promised;
- test crash/power-loss windows and cleanup failures;
- invoke observers outside locks where safe;
- ensure secrets use platform-appropriate protection and never appear in plaintext diagnostics;
- make rollback and error aggregation observable.

## 8. Testing and evidence

Select tests according to risk and contract:
- Unit
- Integration
- Contract/API
- Concurrency
- Stress/performance
- Failure recovery
- Security
- Platform/build/package

For each executed test, record command, environment, exit code, and relevant output. Separate:
- source inspection;
- static analysis;
- compilation;
- unit test execution;
- integration/runtime execution;
- platform/device validation.

Do not infer one category from another. If the local environment cannot run Windows/MSVC/CMake, label those checks NOT RUN or BLOCKED and provide reproducible commands for the user.

## 9. CMake and packaging

- Register sources and tests in the correct owning target.
- Validate Debug and Release configurations when possible.
- Verify install/export/package metadata, transitive dependencies, include paths, and platform guards.
- Avoid adding source files that are not compiled or tests that are not registered.
- Keep dependency versions and registry baselines pinned according to repository policy.

## 10. Security

Review trust boundaries, path traversal, symlink/TOCTOU behavior, deserialization, command execution, plugin loading, network/TLS, authentication, authorization, secret handling, logging, and denial-of-service surfaces as relevant.

Never weaken validation or access control merely to make a test pass. Add negative tests for rejected inputs and unauthorized operations.

## 11. Documentation

Documentation must match implemented behavior. Clearly label planned, partial, unsupported, and verified capabilities. Include ownership, lifecycle, threading, failure, compatibility, security, and test expectations for substantial systems.

## 12. Media workspace separation

Creator Studio and Audio Mixer must remain distinct UI/workspace boundaries. Shared services are allowed only through explicit contracts. Do not share mutable UI state or merge their visual interfaces. Audio processing/export claims require real PCM flow, timing semantics, encoding/muxing, and output validation.

## 13. Review checklist

Before delivery ask:
- Is this the correct owner and level?
- Does the real runtime call the new code?
- Are ownership and lifetimes safe?
- Are concurrency and shutdown behavior defined?
- Are failures observable and recoverable?
- Are tests registered and actually executed?
- Are build/install/package rules correct?
- Are security and privacy boundaries preserved?
- Does documentation describe what exists rather than what is intended?
- Is the diff limited to the task?
