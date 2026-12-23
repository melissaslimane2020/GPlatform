# Level 11 — Control, Commands & Automation

> **Normative architecture specification**
>
> This document defines the intended responsibilities, guarantees, contracts, and production acceptance criteria of Level 11. It describes what this level is required to become; it is not an inventory of the repository's current implementation and must not be read as evidence that every capability described here is already implemented.

## 1. Mission and architectural position

Level 11 is GPlatform's **intent-to-action control plane**. It converts authorized user, editor, runtime, tool, and automation intent into deterministic, validated, observable, and recoverable operations over lower-level systems.

It owns the control semantics around an operation—not the domain data or low-level mechanisms being operated on. It decides:

- what operation is requested and how it is represented;
- which targets the request refers to;
- whether the caller is trusted and permitted to perform it;
- which preconditions, dependencies, and execution constraints apply;
- when and in what order work may execute;
- how a multi-step operation commits or fails;
- how outcomes are recorded, explained, audited, and, where supported, undone;
- how scheduled and event-driven automation is bounded, supervised, and recovered.

Level 11 sits above the systems it controls. It must use their public contracts and must not reimplement their responsibilities.

## 2. Core architectural principles

1. **Explicit intent:** every executable operation has a typed command contract, a schema/version, an origin, a target scope, and defined semantics.
2. **Fail closed:** malformed, ambiguous, stale, unauthorized, out-of-scope, or unverifiable requests do not execute.
3. **Resolve before mutation:** target resolution and validation are distinct from execution. Resolution never silently chooses among ambiguous candidates.
4. **Determinism:** equivalent inputs against the same declared state produce the same plan and ordering, unless a command explicitly declares nondeterministic behavior.
5. **Transactional integrity:** operations that promise atomicity either commit their defined effects or restore the pre-operation state; partial effects must be explicit when true atomicity is impossible.
6. **Least privilege:** authorization is derived from trusted identity and policy services, not caller-constructed claims.
7. **Idempotency and bounded retries:** retries must not duplicate effects; retry policies must be explicit, bounded, and observable.
8. **Durable accountability:** accepted, rejected, executed, failed, cancelled, retried, compensated, and recovered operations have traceable lifecycle records.
9. **Cancellation and deadlines:** long-running work has defined cancellation points, deadlines, and shutdown behavior.
10. **Composable contracts:** modules communicate through stable interfaces and typed outcomes, not hidden global state or direct knowledge of unrelated implementations.
11. **No hidden execution:** previews, validation, planning, and dry-runs must not mutate the project or runtime.
12. **Resource governance:** command count, graph size, recursion, payload size, execution time, concurrency, and retained history are bounded by policy.

## 3. Scope and ownership boundaries

### Level 11 owns

- command definitions, envelopes, schemas, validation, and version compatibility;
- command routing and execution orchestration;
- target interpretation and resolution;
- dependency planning and ordering;
- authorization decisions at command boundaries;
- conditional execution and precondition evaluation;
- scheduling, queues, dispatch, cancellation, and retry coordination;
- transaction coordination, compensation, and recovery policy;
- command history, audit records, and execution diagnostics;
- automation plans, triggers, policies, and lifecycle supervision.

### Level 11 does not own

- scene, entity, asset, project, rendering, audio, video, or runtime domain storage;
- the authoritative identity/session provider or the policy source of truth;
- the underlying job executor, event transport, persistence engine, or resource allocator;
- UI widgets, editor presentation, or user interaction state;
- domain-specific mutation logic that belongs to the controlled subsystem.

Those capabilities are consumed through lower-level APIs. Level 11 must not create parallel sources of truth for them.

## 4. Logical architecture

A production command follows this conceptual pipeline:

`Intent → Envelope → Schema Validation → Identity & Authorization → Target Resolution
→ Preconditions → Dependency Plan → Execution Policy → Dispatch
→ Transaction / Effects → Outcome Verification → History & Audit`

Each stage returns a typed result. A rejected stage prevents later stages from running. The pipeline carries a correlation ID, command ID, idempotency key where applicable, origin, actor context, target scope, deadline, cancellation token, and trace context.

The pipeline is not required to be one monolithic class. It should be implemented as cohesive services with explicit interfaces and a single orchestrator responsible for lifecycle transitions.

## 5. Required capability domains

### 5.1 Command model and registry

The command model defines the stable language of operations.

A command contract must specify:

- globally unique, namespaced command type and schema version;
- typed, validated input and output;
- declared target requirements and scope;
- required permissions and risk classification;
- preconditions and dependency declarations;
- execution mode: read-only, reversible, transactional, or irreversible;
- idempotency behavior and retry safety;
- timeout, cancellation, and resource limits;
- side-effect declaration and affected domain resources;
- compatibility and migration rules.

The registry must reject duplicate or incompatible registrations, expose discoverable metadata, and provide deterministic lookup. Unknown command types and unsupported schema versions must fail explicitly. Dynamic registration must be permission-controlled and safe during concurrent reads.

### 5.2 Command envelope, validation, and routing

Every request is carried in a validated envelope. The envelope separates caller-supplied intent from trusted execution context. Trusted actor identity, permissions, and provenance are injected by platform services; they cannot be elevated by fields supplied in a serialized request.

Validation covers structural schema, semantic constraints, payload limits, version compatibility, target scope, and policy. Routing is explicit, deterministic, and inspectable. No route may bypass authorization, target checks, audit, or required transaction policy.

### 5.3 Entity and resource target resolution

Target resolution converts human- or tool-oriented selectors into verified domain references.

It must support the target forms appropriate to each domain, such as stable IDs, generation-aware handles, scoped names, explicit selections, and structured selectors. A resolver must:

- require an explicit or safely inherited scope;
- validate world/project/session ownership and handle generation;
- distinguish not-found, invalid, stale, inaccessible, ambiguous, and resource-limit outcomes;
- return all bounded ambiguity candidates with stable ordering;
- never choose an arbitrary candidate;
- apply access-control filtering before exposing candidate details;
- define name normalization and locale behavior;
- bind results to a revision/snapshot when the domain supports it;
- require execution-boundary revalidation to prevent time-of-check/time-of-use errors.

Resolution is read-only. It must not create, modify, select, delete, or otherwise mutate targets.

### 5.4 Dependency graph and execution planning

Commands may declare prerequisites, ordering constraints, conflicts, and resource dependencies. The planner builds a validated directed graph and produces a deterministic execution plan.

The planner must detect cycles, missing dependencies, duplicate nodes, contradictory constraints, invalid references, and resource-limit violations. It must distinguish hard dependencies from optional ordering hints, preserve declared semantics, and provide an explainable plan. Independent nodes may execute concurrently only when their read/write sets and declared constraints prove that doing so is safe.

A plan is immutable once accepted for dispatch, or must be versioned and revalidated if replanning is permitted.

### 5.5 Authorization and policy enforcement

Authorization is a mandatory server-side/platform-side gate at every execution boundary.

The decision must be based on trusted authenticated identity, current session state, roles/attributes, resource scope, command risk, and policy. It must support allow/deny decisions with reason codes, policy version, and auditable provenance. Unknown identities, invalid roles, missing policy, expired sessions, malformed claims, and policy-service failures must fail closed.

Authorization is rechecked when delayed or scheduled commands execute; permission granted at enqueue time is not a permanent capability. Sensitive operations may require stronger controls such as explicit confirmation, approval, or separation of duties. Audit output must not leak secrets or protected resource details.

### 5.6 Conditional execution and preconditions

Conditions are typed, bounded, side-effect-free predicates over declared inputs and observable state. The condition system must define evaluation semantics, missing-value behavior, operator compatibility, short-circuit rules, and versioning.

Preconditions are evaluated against a declared state/revision. If the relevant state changes before mutation, the command must revalidate or abort. Conditions must not execute arbitrary untrusted code, access undeclared resources, or mutate the world.

### 5.7 Scheduling, queues, and dispatch

Scheduling governs when accepted commands become eligible to run. It must support immediate and time-based execution, priorities with starvation controls, concurrency limits, ordering constraints, deadlines, cancellation, and graceful shutdown.

Queued work must have explicit lifecycle states and durable recovery semantics where persistence is promised. Dispatch must revalidate authorization, target validity, preconditions, and idempotency. Retry policies require bounded attempts, backoff with jitter where appropriate, retry classification, and a terminal outcome. A retry must reuse the logical idempotency identity and must not silently create a new operation.

### 5.8 Transactional command execution

The transaction coordinator defines the consistency boundary for multi-step commands.

It must support prepare/validate, ordered effect application, commit, rollback, and compensation where domain APIs permit. It must record the transaction state and each completed effect so crash recovery can determine whether to resume, roll back, or compensate safely.

Atomicity must never be claimed across systems that do not share a real transaction boundary. For those workflows, use explicit saga/compensation semantics, idempotent steps, durable progress, and a clear partial-completion result. Irreversible actions require explicit classification and policy.

### 5.9 Command history, audit, and replay

History is an operational record, not the source of truth for domain state. Records should include command identity and version, actor/provenance, origin, target scope, timestamps, correlation/trace IDs, plan summary, policy decision reference, lifecycle transitions, result classification, and safe diagnostics.

History must support bounded retention, pagination, filtering, integrity checks, schema evolution, and privacy-aware redaction. Sensitive payloads and credentials must never be copied into logs by default.

Replay is not blind re-execution. It must distinguish diagnostic reconstruction, deterministic simulation, and actual re-execution. Actual replay requires authorization, compatibility checks, target revalidation, and idempotency/duplicate-effect protection. Undo is supported only where a command declares a valid inverse or compensation contract.

### 5.10 Automation orchestration

Automation composes commands into governed workflows triggered manually, by schedules, or by trusted platform events.

An automation definition must be versioned and validated, with explicit inputs, trigger conditions, permissions, dependencies, concurrency policy, retry policy, timeout, cancellation, and failure behavior. It must support dry-run/preview, bounded fan-out, loop and recursion limits, back-pressure, pause/resume, and safe disablement.

Automation must execute through the same command pipeline as interactive operations. It must not create a privileged bypass. Trigger deduplication and idempotency must prevent event storms or repeated delivery from duplicating effects.

## 6. Cross-level integration contracts

Level 11 is the highest control layer and consumes capabilities from lower levels through public, versioned interfaces.

- **Level 1 — Foundation:** jobs and task execution, event delivery, memory/resource governance, configuration, logging, tracing, dependency services, and runtime lifecycle.
- **Level 2 — Project / Asset / Content:** project and asset commands, resource identity, import/export workflows, dependency-aware content operations, and persistence boundaries.
- **Level 3 — 3D World / Scenes:** world-scoped targets, entity/component operations, scene lifecycle, snapshots, and scene transaction boundaries.
- **Levels 4–9 — Creation and media systems:** domain commands for authoring, rendering, runtime, audio, video, and recording, each retaining ownership of its own domain semantics.
- **Level 10 — Studio UI/UX:** presents command discovery, previews, confirmations, progress, cancellation, history, and diagnostics. UI state is not authorization and must not be treated as trusted execution context.

All cross-level calls must use documented contracts, propagate cancellation and tracing, define error translation, and preserve ownership. Circular dependencies between Level 11 and lower levels are prohibited.

## 7. Security and trust model

The control plane is a security boundary. It must enforce:

- authenticated actor identity and trusted origin;
- authorization on enqueue and again at execution;
- scope isolation across projects, worlds, sessions, and tenants where applicable;
- least-privilege service identities for automation;
- input/schema validation and bounded parsing;
- protection against command injection, confused-deputy behavior, replay attacks, and duplicate delivery;
- secret and personal-data redaction in history, traces, and error messages;
- integrity protection for durable command and audit records;
- rate limits, quotas, and denial-of-service resistance;
- explicit policy for dangerous, destructive, irreversible, or externally visible actions.

No serialized command, UI control, plugin payload, script, or automation definition is trusted merely because it originated inside the application.

## 8. Reliability, concurrency, and lifecycle

The system must define behavior for process shutdown, restart, storage failure, executor failure, dependency loss, event duplication, delayed acknowledgements, cancellation races, and partial external effects.

Concurrency safety requires documented ownership and synchronization for registries, queues, histories, schedulers, and transaction state. Callbacks must not run while internal locks are held unless the contract explicitly guarantees safe reentrancy. Lock ordering and deadlock prevention must be documented.

Durable workflows require atomic record updates, schema migration, corruption detection, recovery checkpoints, and failure-injection coverage. Resource exhaustion must produce bounded, typed failures rather than unbounded memory growth or silent truncation.

## 9. Observability and diagnostics

Every command lifecycle must be traceable from acceptance to terminal outcome. Structured telemetry should expose:

- accepted/rejected counts and reason categories;
- queue depth, wait time, execution duration, and concurrency;
- authorization denials and policy version;
- target-resolution outcomes;
- dependency-plan size and failure reasons;
- retries, timeouts, cancellations, rollbacks, and compensations;
- recovery decisions and unresolved operations.

Metrics must avoid high-cardinality sensitive labels. Logs must be structured and redacted. Diagnostics should explain what happened and why without disclosing protected data. Correlation IDs must propagate across jobs, events, and lower-level calls.

## 10. Testing and verification requirements

Tests must prove behavior at the public contracts and at real integration boundaries. A test file's existence is not evidence of correctness.

Required suites include:

| Suite | Required proof |
|---|---|
| Unit | schemas, registries, validation, selectors, policies, conditions, graph algorithms, state transitions |
| Integration | real command pipeline through target resolution, authorization, planning, dispatch, and domain adapters |
| Concurrency | simultaneous submissions, registry access, queue operations, cancellation races, lock safety |
| Stress / Load | bounded resource use, throughput, queue pressure, large graphs, history retention |
| Failure Recovery | crash points, restart, interrupted transactions, retry state, duplicate delivery, compensation |
| Security | forged context, privilege escalation, cross-scope access, stale identity, malformed payloads, replay |
| Determinism | stable plans, ordering, serialization, and replay under equivalent declared state |
| Compatibility | persisted command versions, migrations, old records, unsupported schema behavior |

Tests must assert both positive and negative behavior, including that rejected commands produce no forbidden side effects. Integration tests must use actual adapters and real implementations, not success-shaped mocks that bypass the behavior under test. Failure tests should inject faults at defined lifecycle boundaries.

## 11. Build, packaging, and developer experience

The level must expose clear CMake targets and public include contracts. Each independently maintained module must declare its dependencies, compile features, test targets, and installation/export behavior. The top-level build must compose modules without duplicate target ownership or hidden source-path assumptions.

Public headers must be self-contained and installable. Consumers must be able to use supported exported targets without depending on private source directories. Optional capabilities must be explicitly gated and must not silently weaken security or correctness when disabled.

Documentation must include architecture, lifecycle/state diagrams, API contracts, concurrency rules, persistence/recovery semantics, security assumptions, examples, and test instructions.

## 12. Production acceptance criteria

Level 11 is production-ready only when all of the following are demonstrated:

1. Every executable command passes through one governed lifecycle with no bypass path.
2. Trusted identity and current authorization are enforced at execution time.
3. Target resolution is scoped, ambiguity-safe, access-aware, and revalidated before mutation.
4. Dependency plans are deterministic, validated, bounded, and explainable.
5. Conditions and previews are side-effect-free.
6. Scheduling provides bounded concurrency, cancellation, deadlines, and defined shutdown behavior.
7. Retries are bounded and idempotent; durable work survives the documented failure model.
8. Transactions provide truthful atomicity or explicit saga/compensation semantics.
9. History and audit are durable where promised, privacy-aware, and sufficient to explain outcomes.
10. Automation uses the same security and execution pipeline as interactive commands.
11. Cross-level integrations use stable public contracts and preserve domain ownership.
12. Unit, integration, concurrency, stress, failure-recovery, security, determinism, and compatibility evidence exists and is reproducible.
13. Build/install/export behavior is verified for supported configurations.
14. No capability is declared complete solely because a class, header, test file, README, or CMake target exists.

## 13. Definition of done for every module

A module is complete only when it has:

- a precise responsibility and explicit non-goals;
- a stable public API and documented invariants;
- a real implementation connected to its intended consumers;
- validated error and lifecycle semantics;
- bounded resource and concurrency behavior;
- security and ownership rules;
- CMake integration, installation/export rules where applicable;
- meaningful tests across the failure modes relevant to its contract;
- operational diagnostics and maintained documentation.

## 14. Architectural outcome

When complete, Level 11 provides one coherent, secure, deterministic, and recoverable way to control GPlatform. Users and higher-level tools express intent; Level 11 validates that intent, proves that it is authorized and well-scoped, plans its effects, executes it under explicit guarantees, and records what actually happened.

**The governing rule is simple: no command executes merely because it can be called. It executes only when its meaning, authority, target, preconditions, dependencies, and execution guarantees have all been established.**
