# Level 6 — Game Runtime and Execution Systems

## Purpose

Level 6 turns the project from an environment that can be edited and rendered
into a runtime capable of executing a game. It coordinates the active game
session, advances simulation, evaluates gameplay rules, processes player and
system input, and manages runtime state transitions.

This directory establishes the architectural boundary for game execution. It
does not claim that every system described here is already implemented.

## Ownership and scope

Level 6 is responsible for:

- Game-session lifecycle: initialize, start, pause, resume, stop, reset, and
  orderly shutdown.
- The game loop and frame/tick orchestration, including fixed-step simulation,
  variable-step presentation coordination, time scaling, and pause semantics.
- Runtime world activation: selecting and activating playable world/scene state
  supplied by Level 3, coordinating transitions, and defining when simulation
  is active.
- Gameplay entity behavior and component execution contracts, including
  lifecycle callbacks and safe registration/removal during simulation.
- Gameplay rules and mechanics: objectives, interactions, triggers, abilities,
  health/damage rules, inventory behavior, and other game-specific systems
  implemented against stable runtime contracts.
- Input routing for gameplay: mapping device input into contextual game actions,
  handling focus, and separating gameplay input from editor/tool input.
- Runtime state machines, scripted sequences, timers, and event-driven
  gameplay coordination.
- Runtime service orchestration and communication between gameplay systems,
  while consuming the shared event, job, memory, configuration, and diagnostics
  facilities owned by Level 1.
- Runtime state snapshots and session transitions needed for save/load or
  checkpoints, through explicit interfaces to the appropriate persistence and
  asset services rather than taking ownership of the project asset registry.
- Runtime error handling, lifecycle diagnostics, and observability for game
  execution.

## Boundaries with other levels

- **Level 1 — Foundation** owns generic jobs, events, memory/resource primitives,
  configuration, logging, tracing, and dependency services. Level 6 uses these
  services and does not duplicate them as gameplay-specific infrastructure.
- **Level 2 — Project and Asset Content Management** owns project assets,
  registries, references, storage, import, processing, and content lifecycle.
  Level 6 requests runtime-ready content through its contracts; it does not
  become a second asset database or project-content store.
- **Level 3 — 3D World and Scenes** owns world/scene structure, hierarchy,
  transforms, spatial organization, and scene lifecycle representation. Level 6
  activates and simulates the appropriate runtime world state through explicit
  contracts; it does not redefine scene ownership.
- **Level 4 — 3D Content Creation and Editing** owns authoring tools and editable
  source geometry/content. Level 6 consumes authored gameplay definitions and
  runtime-ready content, not editor manipulation workflows.
- **Level 5 — Rendering Systems and 3D Engine** owns conversion of scene/content
  data into rendered frames, GPU resources, shaders, lighting, render passes,
  post-processing, and display presentation. Level 6 supplies the runtime state
  and render-facing scene updates; it does not own graphics pipelines or GPU
  rendering.

## Dependency direction

- Level 6 may depend on Levels 1 through 5 through explicit public contracts.
- Levels 1 through 5 must not depend on Level 6.
- Lower levels may expose capabilities consumed by the game runtime, but must
  not contain gameplay policy or depend on gameplay implementation details.
- Circular dependencies are forbidden.

## Architectural invariants

1. Game-session state and simulation state have a clearly defined owner and
   lifecycle; editor state must not accidentally become live game state.
2. Simulation timing is explicit. Fixed-step systems must not silently depend
   on render frame rate, and time scaling/pause behavior must be deterministic
   within the documented runtime contract.
3. Input devices are translated into semantic actions before gameplay systems
   consume them; editor shortcuts and gameplay actions remain appropriately
   isolated.
4. Gameplay systems communicate through documented interfaces/events rather
   than reaching into unrelated systems' private state.
5. Runtime object creation, destruction, and scene transitions occur at defined
   safe points so iteration and references remain valid.
6. Runtime snapshots and persistence formats are versioned and use the
   appropriate storage/content ownership services.
7. Failures in a gameplay subsystem are observable and handled according to an
   explicit policy; unsupported behavior is not represented by fake success.
8. Desktop and Android hosts may differ in platform integration, but must honor
   the same game-session and simulation contracts where applicable.

## Suggested internal areas

These are architectural areas, not claims that corresponding modules already
exist:

- Game Session and Lifecycle
- Main Loop, Clock, and Tick Scheduler
- Runtime World Activation and Scene Transitions
- Gameplay Entity and Component Execution
- Gameplay Rules, Mechanics, and Interactions
- Input Mapping and Action Routing
- Runtime State Machines and Scripting
- Timers, Triggers, and Gameplay Events
- Runtime Snapshots, Checkpoints, and Save Integration
- Runtime Diagnostics and Failure Handling

## World-update scheduling boundary

Level 3 owns the authoritative `SystemScheduler` API, implementation, built-in world-update systems, module build integration, and focused scheduler tests. Level 6 owns the game-session lifecycle and fixed-step game-loop orchestration; it invokes the Level 3 scheduler for simulation ticks and may register runtime-owned systems through the published contract, but it must not maintain a parallel scheduler implementation or scheduler test suite. Level 1 remains the owner of generic jobs, workers, and background scheduling.

## Implementation status

This level is introduced as an architectural directory and scope document.
Concrete modules, build targets, public APIs, platform hosts, and tests must be
added only when their implementations are established and verified.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
