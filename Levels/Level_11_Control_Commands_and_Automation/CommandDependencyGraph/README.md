# Command Dependency Graph

System 101 — the single authoritative home for the command dependency graph in GPlatform.

## Ownership

- Public header: `include/GPlatform/Scene/CommandDependencyGraph.hpp`
- Tests: `tests/CommandDependencyGraphTests.cpp`
- CMake target: `GPlatformCommandDependencyGraph`
- The implementation remains header-only and retains the existing `GPlatform::Scene` API.

## Current behavior

- Registers command nodes by command index.
- Adds prerequisite-to-dependent edges and avoids duplicate edges.
- Produces deterministic topological execution order while preserving index order for ties.
- Rejects self-dependencies and references to missing nodes.
- Detects cycles and rejects execution plans containing a cycle.
- Builds a graph from the existing scene command kinds, including entity creation, rename, and transform sequencing.

## Current boundary

The migrated implementation detects dependency cycles and enforces ordering. It does **not** yet provide a general read/write conflict-analysis API or report conflicting command pairs. That capability must be added here rather than implemented as a parallel graph elsewhere.

## Build

The root project adds this module directly. When `GPLATFORM_BUILD_TESTS` is enabled, this module owns and registers `GPlatform.CommandDependencyGraph`.
