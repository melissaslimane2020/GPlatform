# Asset Reference Resolution

## نظام حل مراجع الأصول

This directory is the single authoritative home for GPlatform's Asset Reference Resolution system.

## Ownership

- Public API: `include/GPlatform/Project/AssetReferenceResolver.hpp`
- Implementation: `src/AssetReferenceResolver.cpp`
- Tests: `tests/AssetReferenceResolutionTests.cpp`

No second resolver implementation or system-owned source, test, or documentation copy may live elsewhere in the repository. Other systems may consume this module through its public API.

## Responsibilities

- Resolve durable asset references by persistent GUID first.
- Validate expected asset type and verified SHA-256 content identity.
- Resolve safe legacy path references where the current registry confirms the same identity.
- Recover moved or renamed assets only through a matching verified content digest and expected type.
- Reject absolute paths, traversal paths, and resolved files outside the configured asset directory.
- Report missing, ambiguous, unsafe, type-mismatched, and content-mismatched references distinctly.
- Rebind a reference's GUID, path, and digest only after an unambiguous successful resolution.
- Validate batches without mutating their input references.

## Dependencies

The resolver consumes the Asset Registry public API and its verified content metadata. The registry remains an independent Level 2 system; this module does not duplicate its index or GUID storage.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 2 may depend on systems in Level 2 and all lower levels (Levels 1 through 1). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
