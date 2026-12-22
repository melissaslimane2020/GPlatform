# FoundationComposition

**Level:** 1 — Foundation.

FoundationComposition is the application-facing composition boundary for Level 1 service instances. It delegates lifecycle policy and execution to the existing `GPlatform::Subsystems::LifecycleOrchestrator`; it does not implement a second registry, dependency resolver, state machine or scheduler.

## Responsibilities

- Retain service instances registered through `RegisterService<T>` through the composition lifetime. Raw `Register(SubsystemDescriptor)` callers remain responsible for capturing/owning their callback dependencies.
- Register service IDs, versions, platform constraints and required/optional dependency edges.
- Adapt typed service callbacks to the existing subsystem lifecycle contract.
- Delegate dependency resolution, ordered initialization/start, reverse stop/shutdown, rollback, snapshots and observer notifications to LifecycleOrchestrator.
- Expose lifecycle results and diagnostics to the application.

## Ownership

This module does not construct platform-specific services or invent their configuration. The application composition root supplies real service instances and callbacks. EventBus, JobSystem, MemoryResources, Configuration, LoggingDiagnostics and TracingProfiling retain ownership of their implementations and service-specific policy. Runtime/Player/Cooker adapters remain in their owning integration module; FoundationComposition introduces no upward dependency on Level 6.

## Registration and lifecycle

Use `RegisterService<T>` with a shared service instance and callbacks returning `Subsystems::Result<void>`. Initialize and shutdown are required; start and stop are optional. Result-bearing cleanup callbacks preserve their original errors.

Register all required providers and dependency edges before calling `Initialize(platform, capabilities)`. Then call `Start()`, `Stop()` when appropriate, and `Shutdown()`. Call Shutdown explicitly when cleanup errors must be observed; the destructor only performs best-effort cleanup.

A composition instance is one-shot. After the first initialization attempt, further registration and initialization are rejected. This avoids pretending that the current orchestrator supports a clean restart from Stopped states. Create a new composition for a new application lifetime.

## Tests

The CTest integration test covers dependency ordering, reverse cleanup, service lifetime retention, reentrant observer reads, invalid/duplicate registration, rollback cleanup errors and aggregated shutdown failures.
