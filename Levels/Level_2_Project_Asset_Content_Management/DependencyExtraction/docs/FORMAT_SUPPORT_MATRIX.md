# Dependency Extraction Format Support Matrix

Status reflects source implementation on 2026-12-17. It is not a claim that tests have executed.

| Type / format | Status | Extraction contract | Known gaps |
|---|---|---|---|
| Model / glTF 2.0 JSON | Partial | Strict JSON parse; requires `asset.version == "2.0"`; validates buffers/images container shapes and buffer byteLength; collects string-valued `uri` members recursively. | No full Khronos schema validation; extension schemas not loaded. |
| Model / GLB 2.0 | Partial | Validates magic, version, total length, JSON-first chunk, 4-byte chunk alignment/bounds, optional single BIN chunk, and rejects unknown/duplicate/out-of-order chunks. | No validation of BIN length against buffer byteLength or all glTF/GLB cross-field constraints. |
| Model / OBJ | Partial | Finds `mtllib` lines, quoted single path, or whitespace-separated path tokens. | Escaped spaces, line continuation, full OBJ grammar. |
| Material / MTL | Partial | Finds common map directives and quoted paths. | Full option arity/grammar and all vendor extensions. |
| Model / FBX and other Assimp formats | Partial | Assimp material texture discovery through a pinned project reader; embedded texture indices checked. | Versioned format coverage and broad fixture matrix are not established. |
| Shader | Partial | Quoted local include scanning; angle-bracket includes ignored. | Lexical only; macros, conditionals, include roots and compiler-equivalent resolution absent. |
| Texture | Reference-free by current contract | Explicit no-dependency extractor. | Sidecar conventions are not modeled. |
| Audio, Video, NativeMesh, Unknown | Unsupported | No extractor is registered; analysis returns UnsupportedFormat. | Dedicated format semantics/parsers required. |

Only formats explicitly listed as reference-free may return a successful empty reference set without parsing. An absent parser is an unsupported result, never an implicit no-op.
