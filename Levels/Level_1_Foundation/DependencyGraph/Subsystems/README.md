# GPlatform Subsystems
Standalone C++20 dependency and lifecycle module. Build: `cmake -S . -B build -DGPLATFORM_SUBSYSTEMS_BUILD_TESTS=ON`, `cmake --build build`, `ctest --test-dir build --output-on-failure`. Installable as `GPlatform::Subsystems`. No editor, renderer or audio SDK dependency.

Required dependencies are validated and ordered deterministically. Startup follows topological order; shutdown follows reverse order. Lifecycle callbacks execute synchronously. Host integrations must provide real host callbacks; this library does not fabricate renderer/audio implementations.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
