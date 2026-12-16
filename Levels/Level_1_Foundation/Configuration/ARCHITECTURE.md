# Architecture

- **Values / Paths:** typed variant values and validated dotted paths.
- **Schema / Validation:** declared type, required, numeric-bound and default metadata.
- **Service / Transactions:** mutex-protected revisioned state; batch updates are validated before publication.
- **Layers / Resolver / Profiles:** explicit precedence, with later layers overriding earlier ones.
- **Serialization / Persistence:** deterministic scalar interchange format and pluggable store interface.
- **Notifications:** callbacks are copied under lock and invoked after releasing it.
- **Recovery:** tries primary then backup and accepts only parseable content.
- **Security:** OS-backed secret protection only; unsupported adapters fail closed.

The library is independent of legacy root-level configuration code. No root CMake files or existing configuration sources are modified by this module.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
