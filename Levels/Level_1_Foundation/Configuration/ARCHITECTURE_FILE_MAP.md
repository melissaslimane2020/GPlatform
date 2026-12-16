# Architecture file map

| Area | Files | Responsibility |
|---|---|---|
| Public API | include/GPlatform/Configuration | Types, service, schema, storage, migration, events |
| Core | src/Core | Revisioned service and atomic transactions |
| Values | src/Values | Typed value helpers |
| Serialization | src/Serialization | Stable scalar format and parser |
| Persistence | src/Persistence, storage | Store contract, memory store, atomic writer |
| Transactions | src/Transactions | Transaction translation unit |
| Recovery | src/Recovery | Primary/backup parse recovery |
| Diagnostics | src/Diagnostics | Diagnostic data contract |
| Security | src/Security, platform | Secret protection boundary and platform primitives |
| Tests | tests | Unit-level API and round-trip checks |
| Examples | examples | Minimal consumer |
| Schemas / Tools | schemas, tools | Interchange schema and offline format validator |

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
