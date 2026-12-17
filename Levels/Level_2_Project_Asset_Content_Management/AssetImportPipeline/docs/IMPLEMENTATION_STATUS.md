# AssetImportPipeline — Implementation Status

## Implemented and connected
- The existing AssetPipeline remains the runtime-facing facade for OBJ, MTL, Assimp interchange, native GPlatform meshes, and WIC image decoding.
- AssetImport/ImportContracts.hpp defines enforced per-source byte, decoded-image byte, and image-dimension ceilings, stable diagnostic stages/error codes, and typed result storage. These are the limits currently implemented; vertex/index/material/dependency/time budgets are not declared as active features.
- AssetImport/SecureAssetPathResolver.hpp/.cpp canonicalizes the project root and source files, rejects absolute/UNC/URI and traversal paths for project assets, resolves relative dependencies, follows filesystem links before containment checks, requires regular files, and enforces per-source byte limits.
- The resolver is called before a decoder opens a source in the runtime-facing model, texture, and material load paths. Filesystem handle pinning against a hostile concurrent path replacement remains a hardening requirement.

## Not yet implemented
- Existing parser failures have not yet all been migrated to the typed ImportResult diagnostics contract.
- Aggregate per-import memory/time budgets and parser-level vertex/index/material limits are not yet wired into every decoder.
- Importer registry, CIR, PBR/scene/skin/animation/morph preservation, dependency graph persistence, content-addressed cache, reimport transactions, JobSystem sessions/cancellation, non-Windows image backends, fuzzing, and benchmarks remain unimplemented.
- No format support claim is expanded by these contracts.

## Validation status
- SecureAssetPathResolverTests.cpp covers project-file resolution, absolute/traversal rejection, dependency containment, missing files, size limits, and invalid roots.
- The test target is registered in the root CMake test configuration.
- Build and tests have not been run in this environment. No runtime or platform validation is claimed.
