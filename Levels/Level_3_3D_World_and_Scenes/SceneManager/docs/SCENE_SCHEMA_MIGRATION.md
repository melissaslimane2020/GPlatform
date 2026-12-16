# Scene Schema Migration Framework

SceneSchemaMigrationRegistry is the sequential, transactional migration pipeline called by SceneSerializer::Load. Each step advances exactly one schema version. Missing steps, unsupported version ranges, and malformed legacy records fail closed. Migration operates on a copy and replaces the caller's records only after every step succeeds. The default registry migrates versions 1–8; v5 and v6 audio records are expanded to the current representation. The loader parses normalized current-schema records into a staging Scene before replacing the live scene. Add future versions by registering a one-version step and updating CurrentVersion and the save header together.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
