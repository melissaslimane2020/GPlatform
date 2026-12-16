# Dependency Extraction

## نظام استخراج الاعتماديات

This directory is the sole authoritative implementation of GPlatform's asset dependency extraction system.

It owns the extractor registry, format-specific parsers, public API, build definition, tests, and documentation. Project packaging consumes this module through its public API; it does not own or duplicate extraction logic.

### Current format coverage

- glTF JSON and GLB containers: external buffer and image URIs.
- OBJ: material-library references.
- MTL: texture-map references.
- FBX: material texture references, including validation of embedded texture indices.
- Shader source: quoted local include references; system includes are ignored.
- Other registered asset types currently report no extracted file references.

### Safety and resolution

References are decoded and resolved relative to their owning asset, canonicalized against the project root, and rejected when they are absolute, escape the project root, malformed, or point to external network resources. The project export service recursively traverses the extracted references and performs missing-asset and dependency-cycle checks.

### Ownership boundary

AssetRegistry remains a separate system and supplies asset type metadata. DependencyGraph in Level 1 remains a general-purpose graph facility; it is not a second asset dependency extractor. Project Management is a consumer of this module.

### Build

The module is added to GPlatformRuntime by src/CMakeLists.txt. Its dedicated tests are registered by the root CMake configuration when GPLATFORM_BUILD_TESTS is enabled.
