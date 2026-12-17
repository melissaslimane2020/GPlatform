# AssetImportPipeline — Implementation Status

## Implemented and connected
- The existing AssetPipeline remains the runtime-facing facade for OBJ, MTL, Assimp interchange, native GPlatform meshes, and WIC image decoding.
- AssetImport/ImportContracts.hpp defines enforced per-source byte, decoded-image byte, and image-dimension ceilings, stable diagnostic stages/error codes, and typed result storage. The implemented limits cover source bytes, decoded image bytes, image dimensions, OBJ/native/Assimp vertex and index counts, MTL/Assimp material counts, and referenced dependency counts. Aggregate process-wide memory and elapsed-time budgets are not implemented.
- AssetImport/SecureAssetPathResolver.hpp/.cpp canonicalizes the project root and source files, rejects absolute/UNC/URI and traversal paths for project assets, resolves relative dependencies, follows filesystem links before containment checks, requires regular files, and enforces per-source byte limits.
- Runtime model, texture, and material entry points resolve canonical project files before opening them. OBJ parsing now records MTL paths without opening them; AssetPipeline resolves MTL paths before parsing and validates each texture reference. Assimp is configured with a custom DefaultIOSystem adapter that routes external file reads through the resolver. OBJ/native/Assimp geometry counts and finite values, MTL/Assimp material counts, and dependency counts are bounded.

## Not yet implemented
- Existing parser failures have not yet all been migrated to the typed ImportResult diagnostics contract.
- Aggregate process-wide memory/time budgets, handle-pinned file opening against hostile concurrent path replacement (TOCTOU protection), complete typed diagnostics from every parser, and robust concave-polygon triangulation are not yet implemented.
- Importer registry, CIR, PBR/scene/skin/animation/morph preservation, dependency graph persistence, content-addressed cache, reimport transactions, JobSystem sessions/cancellation, non-Windows image backends, fuzzing, and benchmarks remain unimplemented.
- No format support claim is expanded by these contracts.

## Validation status
- SecureAssetPathResolverTests.cpp covers project-file resolution, absolute/traversal/URI rejection, dependency containment, symlink escape rejection where supported, missing files, size limits, invalid roots, OBJ geometry import, geometry/material count budgets, an Assimp glTF external-buffer traversal fixture, concave polygon triangulation area preservation, and JobSystem session completion/cooperative cancellation.
- The test target is registered in the root CMake test configuration.
- Build and tests have not been run in this environment. No runtime or platform validation is claimed.
