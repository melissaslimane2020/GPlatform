# Render Quality Reference Pipeline

This module provides a deterministic, device-independent reference implementation for rendering math and output-quality measurement. It is a numerical oracle for GPU implementations and regression tests, not a second graphics-device owner.

## Implemented

- Linear HDR frame storage with explicit layout validation and no implicit clamp before tone mapping.
- Directional diffuse lighting, ambient occlusion and bounded shadow visibility.
- 3x3 percentage-closer filtering (PCF) for depth-map visibility with receiver bias.
- Exposure in EV, thresholded neighborhood bloom, Reinhard/ACES/identity tone mapping and optional linear-to-sRGB encoding.
- Output diagnostics: finite-value validation, mean/min/max luminance, low/high clipping ratios and luminance dynamic range in stops.
- Reference-image PSNR for deterministic image regression comparisons.

## Integration boundary

This is a CPU reference and quality-measurement implementation, not a claim that D3D11 viewport/runtime execute these passes on the GPU. The current D3D11 core creates an SDR R8G8B8A8_UNORM swap chain. HDR monitor signaling, GPU HDR scene targets, GPU lighting/shadow passes and GPU post-processing integration remain separate work and must be capability-probed and verified before being advertised as supported.

Invalid image layouts, non-finite samples and invalid exposure/filter settings fail closed rather than yielding misleading quality scores.
