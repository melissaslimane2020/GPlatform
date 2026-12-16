# Standalone GPlatform Audio Library

`GPlatformAudio` is a first-class CMake target. It owns the audio implementation and exposes
`GPlatform/Audio/AudioEngine.hpp` without requiring the editor, D3D11 renderer, scene editor,
or `GameRuntime`.

## Configure only the audio library

Use a 64-bit toolchain and make miniaudio's header available to CMake (for example through
the vcpkg toolchain used by your target platform):

```sh
cmake -S . -B build-audio \
  -DGPLATFORM_AUDIO_ONLY_BUILD=ON \
  -DGPLATFORM_AUDIO_BUILD_TESTS=ON \
  -DCMAKE_TOOLCHAIN_FILE=/path/to/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build build-audio --config Release
ctest --test-dir build-audio -C Release --output-on-failure
```

The audio-only configuration returns before configuring the Windows editor/player. It is
therefore the supported entry point for independently configuring the audio target with
Windows, Android NDK, Apple, Linux, or macOS toolchains. The target links the platform
libraries required by the selected toolchain and keeps operating-system handles out of the
public GPlatform Audio API.

## Integration in the Windows engine build

The regular GPlatform build also creates `GPlatformAudio` separately and links
`GPlatformRuntime` against it. The runtime facade remains a consumer of the audio
service; the audio implementation is no longer compiled as one of Runtime's private source
files.

## Scope and verification

This change separates the build target and provides an independent configuration path. It
does **not** claim that Android or iOS device backends have been built or validated on real
hardware. The main GPlatform editor/player, scene audio components and serialization,
object-scoped Audio Editor UI, audio event integration, and platform-specific lifecycle
handling remain separate implementation tasks. Run the standalone tests with a real
toolchain before marking any target platform as verified.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 7 may depend on systems in Level 7 and all lower levels (Levels 1 through 6). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
