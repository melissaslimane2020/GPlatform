# Command Parser (System 99)

## Sole authority

This directory is the sole authoritative home of GPlatform's Command Parser.
No parser implementation, parser-specific tests, or parser documentation is
maintained elsewhere in the repository.

The parser converts supported user instructions into a typed command
representation with source locations and diagnostics. Parsing and parameter
extraction are side-effect free. Validation is a separate preflight stage and
must complete before the processor mutates scene state.

## Owned files

- `include/GPlatform/Scene/SceneCommandProcessor.hpp`: command AST,
  diagnostics, parser contract, and scene-command processing entry points.
- `include/GPlatform/Scene/CommandParameterExtractor.hpp`: typed
  `name=value` extraction, unit normalization, and value diagnostics.
- `include/GPlatform/Scene/SceneCommandValidation.hpp`: semantic,
  side-effect-free validation of a complete parsed command batch.
- `src/SceneCommandProcessor.cpp`: tokenizer, English/Arabic command
  grammar, parser implementation, and command application pipeline.
- `tests/SceneCommandParserTests.cpp`: parser, parameter, validation, and
  processing contract tests.
- `docs/COMMAND_PARSER.md`: supported syntax and current boundaries.

## Pipeline

1. Tokenize submitted instruction text while preserving line/column
   locations and quoted values.
2. Parse supported English and Arabic verbs into typed `SceneCommand`
   records.
3. Extract and normalize named parameters, including finite numbers,
   lengths, angles, booleans, percentages, strings, and colors.
4. Reject malformed, duplicate, unknown, or unsupported syntax with
   explicit diagnostics.
5. Validate the complete command batch against the target scene before
   executing any mutation.
6. Pass accepted commands through existing authorization, dependency,
   transaction, and scene-operation contracts.

The parser does not claim unrestricted natural-language understanding.
Unsupported instructions fail explicitly. Language-model adapters must
produce parser-compatible proposals and may not bypass validation or
authorization.

## Dependency boundary

The parser owns command syntax and the normalized command representation.
Scene/world entities, transforms, hierarchy, and domain-specific operations
remain authoritative in Level 3. The parser delegates mutations through
existing scene contracts; it does not own a second scene or ECS.

## Build and tests

The module is added to the root build through `add_subdirectory`. Its
dedicated test target is `GPlatformSceneCommandParserTests`, registered as
`GPlatform.SceneCommandParser` when `GPLATFORM_BUILD_TESTS=ON`.

## Invariants

- Parsing and parameter extraction never mutate scene or project data.
- Every accepted command has a known typed operation and source location.
- Numeric inputs must be finite and within representable bounds.
- Invalid input rejects the complete batch before side effects.
- No unknown command is silently mapped to a supported operation.
- Parser errors are structured diagnostics, not silent fallback behavior.
- This module is the only parser implementation and documentation authority.
