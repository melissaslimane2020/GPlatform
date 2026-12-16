# File map
- include/GPlatform/Subsystems/Subsystems.hpp: complete public contracts.
- Focused headers: stable include entry points for each API concept.
- src/Subsystems.cpp: registry, graph, validation, resolver, lifecycle, rollback, recovery, diagnostics, metrics, query, factory and handle implementations.
- tests/SubsystemsTests.cpp: executable behavior tests.
- integrations/: domain-specific registration bridges.
- cmake/: relocatable CMake package.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
