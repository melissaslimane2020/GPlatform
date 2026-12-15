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
