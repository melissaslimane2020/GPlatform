# Build and test matrix
Configure the standalone project from the Engine directory:
```sh
cmake -S . -B build -DENGINE_BUILD_TESTS=ON -DENGINE_BUILD_EXAMPLES=ON
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```
CTest contains separate unit, integration, concurrency, stress, failure-recovery, and dynamic-plugin tests. Test targets explicitly undefine NDEBUG so assert-based checks remain active in Release configurations.
## Sanitizers (GCC/Clang)
Address + undefined behavior:
```sh
cmake -S . -B build-asan -DENGINE_ENABLE_ASAN=ON -DENGINE_ENABLE_UBSAN=ON
cmake --build build-asan
ctest --test-dir build-asan --output-on-failure
```
Thread sanitizer (separate build):
```sh
cmake -S . -B build-tsan -DENGINE_ENABLE_TSAN=ON
cmake --build build-tsan
ctest --test-dir build-tsan --output-on-failure
```
ASan and TSan cannot be enabled together. UBSan and TSan support depends on GCC/Clang; MSVC currently supports the ASan option only. Sanitizer availability and runtime restrictions depend on the host toolchain.
## Distribution
```sh
cmake --install build --prefix install
```
Consumers use find_package(Engine CONFIG REQUIRED) and link Engine::Engine. A test or build is only considered passed after it has actually been run on the intended target platform.

## Memory benchmark
Build `engine_memory_benchmark` and run `./engine_memory_benchmark 1000000`. It emits CSV with completed operations, elapsed wall time, operations/second, and peak requested bytes. Compare runs on the same machine, compiler, build type, and iteration count; the harness is a measurement tool, not a portable performance guarantee.

## Guarded allocator tests
The dedicated memory-safety test exercises prefix/suffix red-zones, freed-payload mutation during quarantine, double/foreign frees, alignment, and quarantine eviction. Run under ASan/UBSan/TSan in separate instrumented builds. Sanitizers are defect detectors, not proof of absence of defects or production mitigations. Reference: https://clang.llvm.org/docs/AddressSanitizer.html
