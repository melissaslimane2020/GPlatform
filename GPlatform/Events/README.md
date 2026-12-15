# GPlatform Events

Official home for the unified GPlatform event system.

## Scope

This module is the future single public event-system boundary for GPlatform. It will consolidate the existing Core event facilities, RuntimeEventOrchestrator responsibilities, and the useful Engine event capabilities without changing the project's overall architecture or domain behavior.

## Structure

- `include/GPlatform/Events/`: public API headers.
- `src/`: non-template implementation.
- `tests/`: focused event-system test suites.

## Migration contract

The existing `include/GPlatform/Core`, `src/Core`, and `Engine/*/Events` paths are intentionally preserved at this stage. No existing consumer is redirected and no legacy implementation is removed by this structural commit. The new module becomes authoritative only after implementations, consumers, build integration, and tests have been migrated and verified.

## Planned capabilities

Typed events and schemas; subscriptions and scoped cancellation; filters; routing; middleware; synchronous and asynchronous dispatch; bounded queues and priorities; retry and dead-letter handling; event diagnostics; persistence/replay; and explicitly secured distributed transport.

A capability is not considered implemented merely because its header or directory exists.
