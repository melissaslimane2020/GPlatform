# AssetCooking — Implementation Status

**Canonical owner:** `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/`  
**Branch:** `main`  
**Status date:** 2026-12-17

## Ownership and build integration

- [x] Runtime CMake now adds the Level 2 AssetCooking module.
- [x] The module has its own `CMakeLists.txt` and owns registration of `AssetCooker.cpp`, `ProjectExportService.cpp`, public includes, `GPlatformCooker`, and header installation.
- [x] The canonical implementation files already present under Level 2 are the only source paths registered by the module.
- [x] The former Level 6 implementation and nested Level 2 duplicate module paths have been removed after a complete recursive Git tree inventory showed those paths and their files; repository search found no additional source references.
- [x] The former Level 6 roadmap was moved into this module's `docs/` before its old location was removed.
- [x] A module-owned CTest executable now exercises GPACK v1/v2/v3 extraction, payload round-trip, valid v3 SHA-256 verification, corrupted v3 digest rejection, traversal rejection and refusal to overwrite an existing destination.
- [x] GPACK v3 cooking now hashes the exact bytes streamed into the package and back-patches the digest; v2 no longer writes a digest field that its reader does not consume.

## Existing functional capabilities (source inspection)

- GPACK package creation/extraction with versioned format handling.
- SHA-256 content integrity for the modern package format.
- Explicit asset inclusion, progress callback and cancellation.
- Staged extraction and unsafe-path rejection.
- Project manifest/startup scene/startup Timeline validation.
- Scene/Timeline asset reference collection and nested dependency resolution through the separately owned DependencyExtraction service.
- Asynchronous project export snapshots, reports and optional post-cook source hash verification.
- One CLI executable with `cook` and `extract`.

## Not implemented / not verified

- No per-type mesh, texture, audio, shader or animation compilation pipeline is present in the current public API/source path.
- No CookTarget/CookProfile or target capability selection is present.
- No deterministic build contract or reproducibility proof is present.
- No content-addressed Derived Data Cache or incremental recook is present.
- No package signature/trust-store authenticity implementation is present; SHA-256 is integrity, not publisher identity.
- No compression/chunk streaming/delta patch pipeline is claimed.
- No independent runtime package reader is established by this change.
- The new AssetCooking CTest target and the GPACK writer changes have not been built or executed. No fuzzing, benchmark or runtime validation has been run.

## Next implementation gates

1. Build the canonical target with the supported MSVC toolchain and resolve all compile/link issues.
2. Add real module-owned package format, security and integration tests; run them.
3. Fix verified package-format/extraction issues before expanding the format.
4. Separate dependency planning from package serialization while continuing to consume the existing AssetRegistry and DependencyExtraction owners.
5. Add target-aware compiler contracts only alongside at least one real compiler wired to an actual runtime loader.
6. Prove deterministic outputs before implementing/claiming DDC incremental reuse.
