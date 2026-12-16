# GPlatform Subsystems
Standalone C++20 dependency and lifecycle module. Build: `cmake -S . -B build -DGPLATFORM_SUBSYSTEMS_BUILD_TESTS=ON`, `cmake --build build`, `ctest --test-dir build --output-on-failure`. Installable as `GPlatform::Subsystems`. No editor, renderer or audio SDK dependency.

Required dependencies are validated and ordered deterministically. Startup follows topological order; shutdown follows reverse order. Lifecycle callbacks execute synchronously. Host integrations must provide real host callbacks; this library does not fabricate renderer/audio implementations.
