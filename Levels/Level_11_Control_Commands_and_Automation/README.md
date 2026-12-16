# Level 11 — Control Commands and Automation Systems

## Purpose

Level 11 defines GPlatform's command-driven control and automation layer. It
allows users and higher-level workflows to inspect, configure, and operate
supported project, asset, scene, authoring, rendering, runtime, audio, video,
and recording capabilities through explicit commands and repeatable
automation—not only through direct manual interaction.

The level provides a consistent path from a command request to a validated,
observable operation against the subsystem that owns the affected data. It
supports interactive commands as well as reusable automation workflows while
preserving authorization, ownership, dependency direction, and failure
boundaries.

Level 11 is organized into authoritative, independently owned system
modules. Each module owns its implementation, public contracts, tests, and
documentation; integration points in other levels call these APIs without
duplicating their implementation.

System 104, **Conditional Command Execution**, is owned exclusively by
`ConditionalCommandExecution/`. It resolves `IF`, `ELSEIF`, `ELSE`, and
`ENDIF` blocks against a read-only scene state before the selected commands
enter the scene command pipeline. Its implementation, tests, and detailed
contract are maintained inside that module.

## Ownership and scope

Level 11 is responsible for:

- **Command model and contracts:** structured command definitions, parameters,
  target/context references, result types, capability declarations, and
  versioned command schemas.
- **Command discovery and registry:** registration, lookup, categorization,
  availability, metadata, argument schemas, and compatibility of executable
  commands exposed by owning subsystems.
- **Natural-language command interpretation:** optional language adapters
  that translate supported Arabic, English, or other localized requests into
  structured command intents. Language interpretation must never directly
  mutate project or runtime data.
- **Parsing and parameter binding:** syntax parsing, entity/target resolution,
  parameter extraction, type conversion, ambiguity reporting, and
  localization-independent normalized command representation.
- **Validation and planning:** precondition checks, capability and permission
  checks, dependency analysis, conflict detection, execution plans, and
  clear explanations of rejected or partially supported requests.
- **Command execution orchestration:** dispatch to the authoritative APIs of
  the owning lower-level subsystem, with bounded execution contexts,
  cancellation, timeouts where appropriate, and explicit result reporting.
- **Transactions and recovery:** operation grouping, atomicity where supported,
  checkpoints, compensating actions, rollback boundaries, and safe handling
  of partial failures. Undo/redo is available only when the target operation
  provides a valid reversible contract.
- **Automation workflows:** reusable command sequences, dependency graphs,
  parameters, variables, conditions, branching, iteration with safety limits,
  reusable steps, and workflow versioning.
- **Triggers and scheduling:** explicit event-driven triggers, manual runs,
  schedules, and condition-based activation, with lifecycle and concurrency
  controls. Triggers must be opt-in and inspectable.
- **Execution governance:** permissions, confirmation policies for destructive
  or high-impact actions, dry-run/preview, resource limits, sandbox boundaries,
  and protection against recursive or unbounded automation.
- **Execution observability:** structured history, provenance, per-step
  status, progress, diagnostics, audit events, actionable errors, and
  reproducible execution context without exposing secrets.
- **Persistence and portability:** versioned command/workflow definitions,
  migration rules, references to authoritative project resources, and
  import/export contracts. This level does not become a competing asset
  registry or project storage system.
- **Testing and verification:** parser and schema tests, validation tests,
  deterministic workflow tests, failure/recovery tests, permission tests,
  and integration tests against real subsystem contracts.

## Boundaries with other levels

- **Level 1 — Foundation** owns shared infrastructure such as jobs, events,
  configuration, logging, diagnostics, and resource primitives. Level 11
  consumes these services; it does not create parallel infrastructure.
- **Level 2 — Project, Asset, and Content Management** owns project and asset
  identity, registry, storage, import, and content lifecycle. Commands may
  request its public operations, but asset identity and persistence remain
  authoritative there.
- **Level 3 — 3D World and Scenes** owns world, scene, hierarchy, transform,
  and spatial data. Scene commands must execute through Level 3 contracts.
- **Level 4 — 3D Content Creation and Editing** owns geometry, mesh, topology,
  sculpting, and authoring semantics. Level 11 orchestrates declared tools but
  does not implement mesh editing algorithms.
- **Level 5 — Rendering and 3D Engine** owns render resources, pipelines,
  shaders, lighting, and frame presentation. Rendering commands delegate to
  its supported control interfaces.
- **Level 6 — Game Runtime and Execution** owns game sessions, simulation,
  gameplay behavior, runtime input, and execution lifecycle. Level 11 may
  request supported runtime actions but must not replace the game loop or
  become the owner of simulation state.
- **Level 7 — Audio Engine and Audio Workstation** owns audio devices,
  playback, DSP, mixing, spatial audio, and audio workstation processing.
  Audio commands delegate to its public APIs.
- **Level 8 — Video Editing Studio** owns media timelines, editing,
  compositing, grading, preview, and video export. Automation may coordinate
  its workflows but must not duplicate its media-processing engine.
- **Level 9 — Screen Recording and Content Creation** owns capture sources,
  recording sessions, synchronization, encoding, and recording finalization.
  Recording commands use its session and capture contracts.
- **Level 10 — Studio Interface and User Experience** owns menus, command
  entry surfaces, shortcuts, interaction feedback, and UI presentation.
  Level 10 collects and presents user input; Level 11 owns normalized command
  semantics, validation/planning, orchestration, and automation execution.
  The UI must not embed a second command engine or bypass Level 11 policies.
- **Level 11** owns command interpretation and cross-subsystem orchestration,
  not the domain data or algorithms operated on by those commands.

## Dependency direction and integration

- Level 11 may consume public contracts from Levels 1 through 10.
- Levels 1 through 10 must not depend on Level 11 implementation details.
- Owning subsystems expose explicit, versioned command capabilities or
  application-facing operations; Level 11 discovers and invokes those
  contracts rather than reaching into private implementation details.
- Level 10 may submit user-entered commands to Level 11 and present progress,
  results, and errors. The command and automation core must remain usable
  without a graphical UI for headless tools and deterministic testing.
- Cross-subsystem workflows are coordinated here, while each subsystem
  retains authority over its own data, validation rules, and side effects.
- Event-driven automation must avoid implicit feedback loops. Trigger
  provenance, recursion limits, concurrency policy, and loop detection are
  explicit.
- Circular dependencies are forbidden. Integrations use dependency inversion
  and stable public interfaces.

## Architectural invariants

1. Every executable command resolves to a registered capability and a real
   operation in its owning subsystem; unknown or unsupported operations fail
   explicitly.
2. Natural-language interpretation produces a structured proposal. It cannot
   silently execute ambiguous, destructive, or high-impact requests.
3. Target resolution, permissions, preconditions, and domain validation are
   checked before side effects begin.
4. Dry-run and execution plans must describe the operations they can reliably
   predict; they must not claim guarantees unavailable from the target API.
5. Mutations are performed only through authoritative subsystem contracts.
6. Partial failure is reported with completed, failed, skipped, and
   compensatable steps distinguished; rollback is never claimed unless it
   actually completed.
7. Undo/redo is exposed only for operations with explicit reversible
   semantics and valid history context.
8. Automation has bounded execution, resource use, concurrency, retries, and
   iteration. Infinite or uncontrolled recursive workflows are prohibited.
9. Scheduled and event-triggered workflows are visible, controllable, and
   auditable; users can inspect why a workflow ran.
10. Secrets and credentials are not embedded in plain-text command histories
    or workflow definitions.
11. Workflow and command schemas are versioned, validated, and migrated
    without silently changing execution meaning.
12. Execution history records enough context for diagnosis while respecting
    privacy and secret-redaction requirements.
13. Cancellation and shutdown behavior are explicit; cancellation does not
    imply that already committed external side effects were reversed.
14. Tests must exercise real command contracts and failure paths; mock-only
    demonstrations do not establish integration.

## Suggested internal areas

These are architectural areas, not claims that corresponding modules already
exist:

- Command Schema and Versioned Contracts
- Command Registry and Capability Discovery
- Natural-Language Intent Adapter
- Parser, Target Resolver, and Parameter Binder
- Validation, Authorization, and Execution Planner
- Command Dispatcher and Execution Context
- Transaction Coordinator and Compensation
- Undo/Redo History for Reversible Operations
- Automation Workflow Model and Graph Evaluator
- Conditions, Variables, Branching, and Bounded Iteration
- Event Triggers, Scheduler, and Run Queue
- Dry-Run, Preview, and Confirmation Policies
- Execution History, Audit, Progress, and Diagnostics
- Workflow Persistence, Migration, Import, and Export
- Command and Automation Verification

## Authoritative command systems

- **System 101 — Command Dependency Graph:** `CommandDependencyGraph/` is the sole owner of command dependency ordering and cycle detection.
- **System 102 — Command Permission System:** `CommandPermissionSystem/` is the sole owner of command authorization policy and permission evaluation.
- **System 103 — Transactional Command Execution:** `TransactionalCommandExecution/` is the sole owner of transaction state capture, commit/rollback behavior, and transaction-specific verification. Command processors consume its public contract; they do not keep a parallel transaction implementation.

## Implementation status

This level is introduced as an architectural directory and scope document.
Concrete command schemas, language adapters, registries, execution services,
workflow evaluators, triggers, schedulers, persistence, build targets, and
tests must be added only when their implementations are established and
verified. The presence of this directory does not mean that command-driven
control or automation is already operational.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 11 may depend on systems in Level 11 and all lower levels (Levels 1 through 10). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
