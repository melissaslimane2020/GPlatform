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
