# CoreEngineRuntime — Level 1 Foundation

## Ownership

This module owns the **platform/application lifecycle host** for GPlatform. It is deliberately distinct from Level 6's game/simulation runtime: frame scheduling, deterministic simulation, worlds, rendering and gameplay remain Level 6 responsibilities.

The Level 1 runtime is the supported lifecycle boundary through which an application registers and coordinates Foundation services. It delegates dependency resolution, service lifecycle callbacks, rollback, snapshots and lifecycle diagnostics to the existing FoundationComposition / LifecycleOrchestrator; it does not implement a second dependency graph or service state machine.

## Public API

Include GPlatform/CoreEngineRuntime/Engine.hpp and link GPlatform::CoreEngineRuntime.

- Register / RegisterService: register owned service descriptors before initialization.
- Initialize(platform, capabilities): resolve dependencies and initialize services in dependency order.
- Start: start initialized services in dependency order.
- Stop: pause running services in reverse dependency order. A paused runtime may be started again.
- Shutdown: terminal shutdown and release of service instances. Repeated shutdown is safe.
- CaptureSnapshot: capture runtime state, service lifecycle snapshots and a health evaluation.
- EvaluateHealth: evaluate the runtime lifecycle health probe.
- Diagnostics / Metrics: expose the delegated lifecycle diagnostics and metrics.

Lifecycle operations are serialized. Service callbacks must not synchronously call lifecycle operations on the same Engine instance. Registration is closed as soon as initialization begins. Initialization is one-shot; create a new Engine instance for a new application lifetime.

## State model

Created → Initializing → Initialized → Running ↔ Paused → ShuttingDown → Stopped

Any initialization, start, stop or shutdown failure transitions the host to Failed. Failed runtimes reject further starts and require shutdown. The underlying orchestrator remains the source of service-level state and cleanup diagnostics.

## Health integration

The runtime registers a critical lifecycle probe in FoundationHealth. It reports Healthy while initialized/running, Degraded while paused or shutting down, Unknown before initialization/after stop, and Unhealthy after lifecycle failure. Unknown on a critical check is intentionally aggregated as Unhealthy by FoundationHealth's current policy.

This is an actual runtime-owned probe, not a claim that operating-system, storage, network or every subsystem health probe has already been implemented. Each production service must register its own domain-specific checks.

## Verification

The CTest integration test exercises dependency-plan creation, initialize/start/pause/resume/shutdown, idempotent shutdown, late-registration rejection, health aggregation, initialization failure and missing required dependencies. These tests are registered but have not been executed unless reported separately.
