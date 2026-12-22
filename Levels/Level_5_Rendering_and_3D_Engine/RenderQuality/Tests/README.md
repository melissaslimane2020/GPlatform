# RenderQuality visual regression tests

This directory contains the pixel-comparison gate for RenderQuality. The checked-in P3 golden images are deliberately small, reviewable ASCII reference patterns (not screenshots from a live renderer). They provide five named visual-diff fixtures:

- `Fixtures/materials.ppm`: material/color response regions.
- `Fixtures/lighting.ppm`: directional-light falloff and fill-light color.
- `Fixtures/shadows.ppm`: lit, penumbra, hard-shadow and contact-shadow regions.
- `Fixtures/transparency.ppm`: alpha-composited color regions over different backgrounds.
- `Fixtures/depth.ppm`: near/far layer colors and occlusion boundaries.

## Comparison contract

The runner parses P3 PPM images, rejects malformed/truncated data and dimensions that differ, converts sRGB channel values to linear-light RGB, and calculates:

- mean absolute channel error;
- root-mean-square channel error;
- maximum channel error;
- changed-pixel count (maximum channel delta above 0.02);
- PSNR in dB.

A scene passes only when the maximum linear-light channel error is at most 0.02 and mean absolute error is at most 0.005. Every scene emits a red-channel difference image (`*.diff.ppm`) and a JSON report (`*.report.json`) under the build tree. The report records reference/candidate paths, mode, metrics, thresholds and pass/fail state. These files are build artifacts, not repository-root outputs.

## Build and run

Configure the Windows desktop build with tests enabled:

```powershell
cmake -S . -B build -DGPLATFORM_BUILD_TESTS=ON
cmake --build build --config Debug --target GPlatformVisualRegressionTests
ctest --test-dir build -C Debug -R GPlatform.RenderQuality.VisualRegression --output-on-failure
```

The CTest invocation performs fixture readability and comparator self-checks, including a deliberate full-frame color corruption that must be rejected. It writes reports and diff images to the configured build directory.

To exercise the capture-input path with renderer output, export each corresponding scene as an 8-bit sRGB P3 PPM using the fixture dimensions and names, then invoke:

```powershell
build\Levels\Level_5_Rendering_and_3D_Engine\RenderQuality\GPlatformVisualRegressionTests.exe --candidate-dir C:\renderer-captures --artifact-dir C:\renderer-captures\visual-regression-report
```

The candidate directory must contain `materials.ppm`, `lighting.ppm`, `shadows.ppm`, `transparency.ppm`, and `depth.ppm`. A missing, malformed or dimension-mismatched capture fails the run. The candidate directory is never silently substituted with a golden when explicitly supplied.

## Renderer integration boundary

This test target is an actual image-diff and artifact-reporting gate, but the checked-in 4x4 patterns are comparator fixtures, not full-resolution scene renders and do not pretend to render a complete scene. The current shared RenderQuality API operates on CPU-side frame data and quality functions; it does not expose a renderer-owned offscreen scene submission/readback contract. Therefore the default CTest run verifies fixture integrity and comparator behavior, while a live renderer regression is established only when actual captures are supplied with `--candidate-dir`.

A future backend adapter must render the same deterministic scene definitions and read back the final post-processed output before invoking this comparator. It must preserve alpha blending, depth testing, material inputs, lighting and shadow settings in the capture contract. Until those adapters exist for a backend, no live-backend pass is implied by the self-check.
