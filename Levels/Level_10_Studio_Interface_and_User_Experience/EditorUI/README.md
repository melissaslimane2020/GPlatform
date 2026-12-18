# System 86 — Editor UI

This directory is the sole authoritative home for the GPlatform editor user-interface system.

## Ownership

- Public API: `include/GPlatform/Editor/`
- Implementation: `src/`
- System tests: `tests/`
- Build integration: this module's `CMakeLists.txt`

The module owns editor panels and workspace windows, and Creator Studio windows.

## Integration

The `GPlatformEditorUI` target is built by the main application through this module. The application entry point and platform host remain outside this module and consume its public API.

## Single-source-of-truth rule

Do not add parallel Editor UI implementations elsewhere in the repository. New Editor UI APIs, implementations, and tests belonging to Editor UI belong here. External systems may include this module's public headers and link its target, but must not duplicate its implementation.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 10 may depend on systems in Level 10 and all lower levels (Levels 1 through 9). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.


## Android Vulkan validation controls

The Android Devices & Performance Analysis window now includes a separate
Vulkan validation section for the reviewed layer lock, Khronos Android binary
ZIP and LICENSE.txt, device-bound validation session JSON, Begin layer session, and
Restore/End. Begin requires the target app to be installed, debuggable and stopped. It verifies the pinned archive and target app eligibility before copying
the locked ABI library into app-private storage and changing per-app GPU debug
settings. Close the app before End; it restores the prior settings and removes only the temporary
private layer file installed by that session.

The UI does not label the layer as active after provisioning. It explicitly
states that runtime activation must be confirmed by querying the Level 5
renderer validation status after Vulkan instance creation. The session JSON
must be stored outside the generated project/source tree.

The current editor controls cover archive verification, app-private layer
provisioning, and reversible session cleanup. They do not yet provide runtime
profile selection or a live diagnostics stream; the Level 5/6 runtime status
API is available, but connecting it to the editor report view remains an
acceptance item.

## Android Shader Compiler window

The Android Devices & Performance Analysis window now opens a dedicated Shader Compiler window. It launches the Level 2 Vulkan AOT pipeline or the OpenGL ES 3.0 source-preparation pipeline asynchronously, with manifest/output/cache/NDK/toolchain-lock selection, cancellation and operation logs.

The result view checks the report schema identifier, backend-specific status, target, runtime-compilation flag and artifact count before presenting success. Vulkan status means host glslc compilation, SPIR-V validation and reflection completed; it does not claim target-device pipeline creation. GLES status means source-policy preparation only and explicitly states that the GLES driver compile/link step remains required. The view reports compiler/source-cooker version, target, artifact count, cache hits and total duration. It rejects missing, stale or malformed reports rather than inferring success from process exit alone.
