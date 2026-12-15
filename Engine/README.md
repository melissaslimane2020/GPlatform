# Engine
Standalone C++20 runtime library. It is intentionally independent of GPlatform-specific systems and third-party libraries.
## Build
```sh
cmake -S . -B build -DENGINE_BUILD_TESTS=ON -DENGINE_BUILD_EXAMPLES=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```
CMake target: `Engine::Engine`. The exact implementation boundary and pending work are documented in `docs/IMPLEMENTATION_STATUS.md`.
