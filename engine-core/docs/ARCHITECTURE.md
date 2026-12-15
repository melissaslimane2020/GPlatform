# Core & Engine Runtime Architecture

## Mission
Provide shared, platform-neutral runtime services to GPlatform applications and specialized engine systems.

## Dependency direction
Applications and specialized systems depend on Core contracts. Core must not depend on Character Creator, Rendering, Physics, Editor, Android UI, or Desktop UI. Platform-specific implementations sit behind Core-owned abstractions.

## Architectural layers
1. Public contracts and stable value types.
2. Runtime orchestration, lifecycle, and subsystem coordination.
3. Shared services: time, jobs, events, resources, memory, I/O, configuration, diagnostics.
4. Platform adapters for Android and Desktop.
5. Test adapters and validation infrastructure.

## Invariants
- No circular module dependencies.
- No global mutable service locator as a substitute for explicit dependencies.
- Every owned resource has a documented lifetime and disposal path.
- Every asynchronous operation defines cancellation and failure behavior.
- A service is not complete until a real consumer uses it and tests cover its contract.

## Integration rule
Reuse or adapt existing GPlatform capabilities before introducing parallel implementations. Record the source paths and migration plan for every adopted service.
