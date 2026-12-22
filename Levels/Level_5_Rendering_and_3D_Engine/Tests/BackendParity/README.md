# Backend parity reference and image-diff tests

This target establishes a deterministic image-comparison foundation for Level 5. It loads checked-in P3/PPM reference images, converts sRGB encoded samples to linear-light RGB, and evaluates maximum per-channel and mean absolute error under explicit backend profiles.

## Reference fixtures

- `color_ramp.ppm`: grayscale transfer-function samples and RGB primary/cyan channel-order checks.
- `checkerboard.ppm`: high-frequency boundaries and channel-order diagnostics.
- `occlusion_bands.ppm`: stable material/depth-band layout for a future scene-capture fixture.

These are **reference-pattern images**, not screenshots captured from a live renderer. They are intentionally small, text-based PPM assets so the test suite remains deterministic and does not require binary assets or a GPU to validate its comparator.

## Backend profiles

All thresholds are in linear-light RGB after sRGB EOTF. D3D11 and D3D12 use a tighter profile; Vulkan and GLES have separately declared wider profiles to account for implementation precision. A comparison fails on a dimension mismatch, any channel above the maximum per-channel threshold, or a mean error above the profile threshold.

| Backend | Maximum channel error | Mean absolute error |
|---|---:|---:|
| D3D11 | 0.0040 | 0.0010 |
| D3D12 | 0.0040 | 0.0010 |
| Vulkan | 0.0080 | 0.0020 |
| GLES | 0.0120 | 0.0030 |

## Build and run

Configure the normal Windows desktop build with `-DGPLATFORM_BUILD_TESTS=ON`, build `GPlatformBackendParityTests`, then run:

```powershell
ctest --test-dir <build-directory> -R GPlatform.BackendParity.ReferenceAndTolerance --output-on-failure
```

## Important integration boundary

The repository currently exposes no common offscreen scene-render/capture interface spanning D3D11, D3D12, Vulkan and GLES. D3D11/D3D12 are desktop Windows targets while the Vulkan/GLES targets are Android-toolchain-specific. Therefore this commit does **not** claim that four live backends have rendered the same 3D scene, and it does not fabricate backend screenshots. The test validates the image format, color-space conversion, tolerance profiles, and regression decision logic against checked-in golden patterns. A true cross-device scene-parity gate still requires backend-owned deterministic scene submission and readback adapters, plus platform runners capable of executing each API. Until those adapters exist, missing backend captures must remain an explicit infrastructure gap rather than a passing parity result.
