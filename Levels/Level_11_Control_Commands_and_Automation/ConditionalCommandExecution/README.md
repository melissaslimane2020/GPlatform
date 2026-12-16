# Conditional Command Execution

**System 104 — sole authoritative module**

This module owns the conditional command directive processor, its public header,
the condition-language contract, and its integration tests. No duplicate
implementation or system-specific documentation is maintained elsewhere.

## Responsibilities

- Resolve `IF`, `ELSEIF`, `ELSE`, and `ENDIF` blocks before command parsing.
- Evaluate expressions against a read-only view of the scene and selected entity.
- Support nested branches (maximum depth: 32), boolean operators, comparisons,
  parentheses, and quoted string literals.
- Reject malformed structure, unknown identifiers, and invalid comparisons
  before any scene mutation.
- Pass only the selected command branch to the existing scene command pipeline.

## Integration

`SceneCommandProcessor` remains the scene-owned orchestration entry point and
calls this module before parsing, validation, dependency analysis, and
transactional execution. The conditional evaluator itself is owned here.

## Build

The `GPlatformConditionalCommandExecution` CMake interface target exports the
module's public include directory. The repository's main test configuration
also registers `GPlatformConditionalCommandExecutionTests`.

## Public API

- `GPlatform/Scene/ConditionalCommandProcessor.hpp`
- `ConditionalCommandProcessor::Resolve(source, scene, selectedEntity)`

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 11 may depend on systems in Level 11 and all lower levels (Levels 1 through 10). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
