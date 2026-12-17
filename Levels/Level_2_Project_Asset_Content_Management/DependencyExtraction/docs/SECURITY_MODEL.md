# Dependency Extraction Security Model

## Trust boundary

Project asset files, registry paths, references embedded in imported assets, and third-party parser input are untrusted. The service performs no network fetches and never executes shaders, scripts, plugins, or external tools.

## Controls implemented

- Registry IDs must be non-empty and unique.
- Registered paths must be relative, contain no explicit dot/parent components, resolve to existing regular files, and remain under the canonical project root.
- Duplicate canonical asset paths are rejected.
- Windows secure reads open files through handles and compare the opened file's final path with the canonical project root.
- Per-file reads are capped at 512 MiB.
- References reject network/UNC forms, drive-qualified and rooted paths, parent traversal, raw alternate separators, malformed percent escapes, encoded slash/backslash, NUL/control bytes, and canonical targets outside the project root.
- Percent decoding occurs once. URI fragments are removed before filesystem resolution.
- glTF JSON parsing rejects malformed JSON and validates the glTF 2.0 asset version and relevant buffers/images shapes.
- GLB parsing validates header, declared length, chunk bounds/alignment, ordering, and supported chunk types.
- Traversal is iterative and bounded by asset, edge, depth, per-asset reference, total reference, and elapsed-time budgets.
- Cancellation is propagated through secure file-read loops, glTF JSON parser callbacks, line-based scanners, and Assimp progress callbacks; third-party interruption still depends on callback cadence.
- Failed/cancelled analysis results do not expose partial graph edges.
- Extractor output is also transactional: a failing callback cannot publish its partial reference vector.

## Explicit limitations

- The pinned Windows reader is not a full handle-relative directory traversal API. Reparse-point race behavior still requires adversarial testing.
- Unicode normalization and full Unicode case folding are not implemented; Windows path-key matching currently applies ASCII case folding.
- Assimp cancellation depends on its progress callback cadence and does not guarantee immediate interruption inside every importer operation.
- No fuzz campaign, race harness, or sanitizer run has been performed as part of this implementation.
- File-size limits do not constitute a complete CPU/memory sandbox for third-party parsers.

Security claims must remain scoped to these controls. Do not describe the module as race-proof or fully hardened.
