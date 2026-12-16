# GPlatform Levels

This directory is the central build and dependency boundary for GPlatform's
level-based architecture.

## Levels

- **Level_1_Foundation** — shared engine infrastructure required by every higher
  level. It contains eight build modules: CoreEngineRuntime, JobSystem, EventBus,
  MemoryResources, Configuration, LoggingDiagnostics, TracingProfiling, and
  DependencyGraph.

Higher-level directories are introduced when their systems have defined public
APIs, real implementation targets, dependency declarations, and verification
coverage. Empty level folders or placeholder modules are intentionally not
created merely to reserve names.

## Dependency direction

- Level 1 must not depend on Level 2 or any higher level.
- Level 2 may depend on Level 1.
- Level 3 may depend on Levels 1 and 2.
- Each subsequent level may depend only on itself and lower levels.
- Circular dependencies are forbidden.

## Build integration

The root CMake project adds the existing implementation libraries and then
composes them through `GPlatform::Level1::Foundation`. The editor, player, and
cooker link this aggregate. Individual modules expose namespaced targets under
`GPlatform::Level1::`; implementation files and public include paths remain in
their existing locations until a reviewed migration can preserve compatibility.

See [Level 1 Foundation](Level_1_Foundation/README.md) for the exact target-to-
implementation map and the current extraction boundaries.
