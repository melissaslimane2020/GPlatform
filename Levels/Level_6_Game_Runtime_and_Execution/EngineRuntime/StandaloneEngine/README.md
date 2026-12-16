# Engine
Standalone C++20 runtime library, independent from GPlatform application subsystems.
## Build
```sh
cmake -S . -B build -DENGINE_BUILD_TESTS=ON -DENGINE_BUILD_EXAMPLES=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
cmake --install build --prefix install
```
Consumer project:
```cmake
find_package(Engine CONFIG REQUIRED)
target_link_libraries(MyApp PRIVATE Engine::Engine)
```
See docs/IMPLEMENTATION_STATUS.md for implemented behavior and known limitations, and docs/TESTING.md for concurrency, stress, and sanitizer configurations. Tests have been authored but must be run on the target toolchains before claiming validation.

See [RECOVERY_DURABILITY.md](docs/RECOVERY_DURABILITY.md) for Journal size limits, replay integrity, rollback behavior, and storage durability boundaries.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
