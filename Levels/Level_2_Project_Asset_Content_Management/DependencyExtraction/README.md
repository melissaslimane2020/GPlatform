# Dependency Extraction

## نظام استخراج الاعتماديات

This directory is the sole authoritative implementation of GPlatform's asset dependency extraction system.

It owns the extractor registry, format-specific parsers, recursive dependency-resolution service, public APIs, build definition, tests, and documentation. Project packaging supplies scene and Timeline root references and consumes the resolved dependency graph through this module; it does not own or duplicate extraction logic.

### Current format coverage

- glTF JSON and GLB containers: external buffer and image URIs.
- OBJ: material-library references.
- MTL: texture-map references.
- FBX: material texture references, including validation of embedded texture indices.
- Shader source: quoted local include references; system includes are ignored.
- Other registered asset types currently report no extracted file references.

### Safety and resolution

References are decoded and resolved relative to their owning asset, canonicalized against the project root, and rejected when they are absolute, escape the project root, malformed, or point to external network resources. The module recursively traverses extracted references and performs missing-asset, missing-GUID, dependency-cycle, and cancellation checks before returning the resolved asset graph.

### Ownership boundary

AssetRegistry remains a separate system and supplies asset type metadata. DependencyGraph in Level 1 remains a general-purpose graph facility; it is not a second asset dependency extractor. Project Management is a consumer of this module.

### Build

The module is added to GPlatformRuntime by src/CMakeLists.txt. Its dedicated tests are registered by the root CMake configuration when GPLATFORM_BUILD_TESTS is enabled.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 2 may depend on systems in Level 2 and all lower levels (Levels 1 through 1). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
