# miniaudio dependency policy

**Owner:** Level 7 — Audio Engine and Audio Workstation  
**Dependency:** miniaudio  
**Approved version:** `0.11.26`  
**Upstream release/tag:** [mackron/miniaudio 0.11.26](https://github.com/mackron/miniaudio/tree/0.11.26)  
**License expression:** `Unlicense OR MIT-0`  
**Status:** Approved dependency baseline. Platform/backend qualification remains separate.

## 1. Decision and scope

GPlatform uses miniaudio as the native audio-device and stream abstraction behind Level 7's public, platform-neutral audio API. It is a private implementation dependency of `GPlatformAudio`; public GPlatform headers must not expose miniaudio types or require consumers to include `miniaudio.h`.

The only approved version for this dependency baseline is **0.11.26**. Do not use an unversioned system package, a developer's manually copied header, a floating Git branch, or an unreviewed newer release.

## 2. Version pin and reproducible acquisition

The repository's dependency source of truth is:

- `vcpkg-configuration.json`: builtin registry baseline `db20020a4860fff83f4345c0f67f24eba553b7d7`.
- `vcpkg.json`: direct `miniaudio` dependency plus an explicit override to `0.11.26`.
- At that exact registry baseline, the miniaudio port is version `0.11.26`, with the upstream repository `mackron/miniaudio`, a fixed source revision and SHA-512 archive verification in the port recipe.

The port recipe at the pinned baseline records this source SHA-512:

```text
5b5031bc41e57c8f46a3a27c240bc69a7e2e3180d914329c0b73122ad7d678a77dfb5e5018042ef36ccd25bf00151802908dc8166c906edbf739029bf6017c29
```

Restore dependencies from a clean checkout using the same vcpkg executable/toolchain revision approved by the project:

```sh
vcpkg install --triplet <project-triplet>
cmake -S . -B build/audio \
  -DCMAKE_TOOLCHAIN_FILE=<vcpkg-root>/scripts/buildsystems/vcpkg.cmake \
  -DVCPKG_TARGET_TRIPLET=<project-triplet> \
  -DGPLATFORM_AUDIO_ONLY_BUILD=ON \
  -DGPLATFORM_BUILD_TESTS=ON \
  -DGPLATFORM_AUDIO_BUILD_TESTS=ON
cmake --build build/audio --config Release --parallel
ctest --test-dir build/audio -C Release --output-on-failure
```

The explicit `vcpkg install` is optional when CMake manifest mode is enabled by the vcpkg toolchain; the toolchain restores the manifest automatically. Do not commit `vcpkg_installed/`, generated package caches, or a copied `miniaudio.h`.

Level 7 CMake resolves the header only from `VCPKG_INSTALLED_DIR/VCPKG_TARGET_TRIPLET/include`, rejects a caller-supplied path outside that directory, and checks `MA_VERSION_MAJOR`, `MA_VERSION_MINOR`, and `MA_VERSION_REVISION` against `0.11.26`. This prevents an unrelated system header from silently satisfying the build.

## 3. License and distribution notice

The upstream license file offers two alternatives: **Unlicense (public-domain dedication)** or **MIT No Attribution (MIT-0)**. The vcpkg port declares `Unlicense OR MIT-0`. GPlatform retains the complete upstream `LICENSE` text at [ThirdPartyNotices/miniaudio-LICENSE.txt](../../../ThirdPartyNotices/miniaudio-LICENSE.txt).

Distribution requirements:

1. Preserve the complete miniaudio license notice in source distributions and in binary/SDK distributions that include or redistribute miniaudio.
2. Keep the third-party notice file in release packaging; do not rely on a developer machine's vcpkg cache to supply legal notices at customer install time.
3. Do not claim miniaudio is authored by GPlatform. Identify it as a third-party dependency and link to its upstream project.
4. Re-check the exact license file and vcpkg port metadata on every dependency update. A change to the license expression or notice text is a release-blocking review item.
5. The current license permits either alternative. GPlatform's notice preserves the upstream text without modifying it; distribution/legal review may select and document the applicable alternative for a specific release.

## 4. Backend and API support matrix

The table separates upstream backend availability from what this repository currently configures and what GPlatform may claim. A CMake branch or successful compile is not runtime/hardware qualification.

| Platform / API family | Upstream miniaudio backend | GPlatform integration evidence | Product claim |
|---|---|---|---|
| Windows WASAPI | Available | Windows branch links the native libraries and uses miniaudio; no device/driver qualification record is present | Build path present; not hardware-qualified |
| Windows DirectSound / WinMM | Available upstream | No separately selected or qualified GPlatform backend profile | Not separately promised |
| Apple CoreAudio | Available | Apple branch links CoreAudio, AudioToolbox, CoreFoundation and AudioUnit | Build path present; macOS/iOS runtime qualification pending |
| Android OpenSL ES | Available | Android branch explicitly links OpenSLES and the Android system libraries | Partial integration; physical-device qualification pending |
| Android AAudio | Available upstream on supported Android versions | No approved GPlatform AAudio profile or evidence record in this baseline | Not qualified; do not advertise |
| Linux ALSA | Available upstream | Unix link path exists; distribution/device runtime evidence is not recorded | Not qualified |
| Linux PulseAudio | Available upstream | Unix link path exists; server/runtime evidence is not recorded | Not qualified |
| Linux JACK | Available upstream | No GPlatform JACK qualification profile is recorded | Not qualified |
| WebAudio | Available upstream for Web builds | This repository's Level 7 native CMake target is not a WebAudio build | Not in the native target support matrix |
| Null backend | Available upstream for silent/offline operation | No product runtime profile is declared here | Test/development use only if explicitly selected; not a hardware backend |

**Important:** This matrix is intentionally conservative. The only claims currently supported by repository evidence are that the corresponding build integration exists. It does not certify OS versions, devices, drivers, latency, full-duplex behavior, hot-plug recovery, suspend/resume, or long-running stability. Those require evidence under [PLATFORM_QUALIFICATION.md](PLATFORM_QUALIFICATION.md).

## 5. API boundary

- miniaudio types, callbacks and headers remain private to Level 7 implementation files.
- `GPlatformAudio` owns the device abstraction and maps native miniaudio results into GPlatform-owned status/error types.
- Public C++ and C ABI contracts must not expose `ma_device`, `ma_context`, `ma_format`, or other miniaudio declarations.
- Consumer levels use Level 7 public APIs and do not initialize miniaudio or link a second miniaudio implementation.
- Only one translation unit in the final link image may define `MINIAUDIO_IMPLEMENTATION`. Any future source integration must preserve this single-definition rule.
- Decoder/encoder availability is a separate concern from device backend availability. Do not infer media-format support from this dependency or enable optional codec macros without separate format and licensing review.

## 6. Update procedure

An update is a coordinated dependency change, not a floating version bump:

1. Open the upstream release notes and compare the complete upstream license file.
2. Select an exact released tag. Do not use `master`, a branch name, or a floating version range.
3. Update the vcpkg registry baseline if needed, then update the `miniaudio` override in `vcpkg.json` to the exact version available at that baseline.
4. Verify the pinned vcpkg port's upstream repository, source revision and SHA-512. Never copy a hash from an unrelated release.
5. Update the CMake expected version triplet and this policy document in the same change.
6. Restore from a clean vcpkg manifest install and verify the actual header macros and retained license notice.
7. Build and test the audio-only profile, the desktop generator/install-consumer matrix, and the Android NDK matrix where the relevant toolchains are available. Run the audio contract, capture, playback, lifecycle, and integration tests.
8. Re-run platform qualification for every backend whose behavior may have changed. Record exact OS, compiler, target triplet, device/driver, test output and commit SHA.
9. Review real-time callback safety, ABI/API compatibility, binary redistribution notices and any codec configuration changes before approval.
10. Merge the version, pin, CMake check, notice and evidence together. A dependency update is not complete while any of these disagree.

## 7. Change-control rules

- No unpinned or developer-local miniaudio header may be accepted as a build input.
- No automatic latest-version update is permitted.
- No dependency update may silently change backend selection or decoder/encoder configuration.
- A version mismatch must fail at CMake configure time, not become a warning.
- Missing hardware evidence must remain **Not qualified**.
- The approved version changes only through the update procedure above and review by the Level 7 owner.
