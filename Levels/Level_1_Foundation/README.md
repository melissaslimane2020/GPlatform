# Level 1 — Foundation

This directory is the build-facing composition boundary for the eight foundational
systems. It is not a set of empty placeholders: each child CMake module validates
and links to an existing compiled GPlatform library, and the resulting aggregate
is consumed by the editor, player, and cooker targets.

## Systems and current implementation ownership

| Level 1 module | Current implementation/build owner |
|---|---|
| CoreEngineRuntime | `GPlatformCoreEngineRuntime` (compiled from `src/Core/EngineRuntime.cpp` and `src/Core/Logger.cpp`) over `GPlatformRuntime`. |
| JobSystem | `src/Core/JobSystem.cpp`, compiled as the independent `GPlatformJobSystem` static library and linked publicly by `GPlatformRuntime`. |
| EventBus | `GPlatformEvents` from `GPlatform/Events/CMakeLists.txt`. |
| MemoryResources | `EngineMemory` from `Engine/Memory/CMakeLists.txt`. |
| Configuration | Active application configuration sources `src/Core/Configuration*.cpp`, compiled into `GPlatformRuntime`. |
| LoggingDiagnostics | `GPlatformDiagnostics` logging and sink implementation. |
| TracingProfiling | `GPlatformDiagnostics` tracing and profiling implementation. |
| DependencyGraph | `GPlatformSubsystems` dependency resolver, validator, graph and lifecycle implementation. |

## Build contract

The root build adds the existing Memory and Subsystems libraries before this
composition. Each module fails configuration if its required implementation target
is absent. The aggregate target is `GPlatform::Level1::Foundation`; child targets
are namespaced under `GPlatform::Level1::`.

## Important implementation boundary

The Level 1 directories establish stable module names and actual CMake dependency
edges. CoreEngineRuntime and JobSystem are independent compiled libraries; EventBus,
MemoryResources, Diagnostics, and DependencyGraph link to their existing compiled
libraries. The Configuration facade still links to the active implementation in
GPlatformRuntime. The legacy source files and public headers have not all been
physically moved here, and similarly named systems from the separate `Engine/` tree
have not been merged into the application runtime. In particular, Configuration currently compiles as part of `GPlatformRuntime`; extracting it into an independent compiled library requires a separate source/API migration and regression build. JobSystem has already been extracted into its own compiled target.
Existing source paths and public include paths are intentionally preserved.

Level 2 and higher must depend on these public Level 1 targets, not on private
implementation file paths. Level 1 must never depend on a higher level.
