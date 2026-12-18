# Android Texture Compression Tools: GPU-Ready Texture Cooking and Production Integration for GPlatform

> **Document type:** Engineering architecture, toolchain, asset pipeline, runtime contract, validation, and production acceptance  
> **Target platform:** Android games exported by GPlatform  
> **Owning subsystem:** Level 2 - Project Asset Content Management / AssetCooking  
> **Runtime consumers:** Level 5 - Rendering and 3D Engine; Level 6 - Game Runtime  
> **Build and delivery:** Android Gradle Plugin, Gradle, Android App Bundle, Play Asset Delivery, APK  
> **Graphics APIs:** Vulkan and OpenGL ES  
> **Core formats:** ASTC, ETC2/EAC, with ETC1 only for explicitly supported legacy targets  
> **Interchange/container formats:** KTX2 and other validated engine asset containers

---

## 1. Purpose and production objective

This document defines how GPlatform should transform source textures into GPU-native compressed assets suitable for Android devices, how to choose formats for heterogeneous mobile GPUs, and how to make the process deterministic, measurable, debuggable, and safe for production.

The goal is not simply to run an image compressor. A production texture pipeline must preserve the meaning of each texture, choose a GPU format supported by the target device family, generate mipmaps correctly, package all required variants, validate the output, and make the runtime select a compatible representation without silently decompressing large textures into RAM.

A successful implementation must:
- Discover the texture semantics and intended color space of each source asset.
- Select compression formats per asset class and target capability profile.
- Generate correct mip chains and alpha behavior.
- Use hardware-sampleable block-compressed formats where supported.
- Produce explicit fallbacks for devices outside the primary profile.
- Keep source assets immutable and preserve reproducible cooking metadata.
- Cache outputs using complete content/tool/configuration keys.
- Validate both binary structure and actual GPU sampling.
- Integrate with Vulkan and OpenGL ES without assuming identical capability exposure.
- Package the right variants into APK/AAB or asset packs.
- Avoid runtime CPU decompression except as a deliberate, budgeted fallback.
- Measure quality, package size, memory footprint, load time, and rendering behavior.
- Make every selected format and fallback explainable in build reports.

The presence of this guide does not mean these tools or pipelines are already implemented in GPlatform. Implementation and device qualification are separate engineering work.

## 2. Texture compression fundamentals

### 2.1 File compression versus GPU texture compression

PNG, JPEG, WebP, and similar image formats primarily reduce file size. The GPU cannot generally sample those files directly as ordinary texture images. The CPU or a decoder must expand them into pixels, after which the data is uploaded to GPU memory.

GPU texture compression uses formats designed for texture sampling. The GPU reads compressed blocks and decodes texels during texture access. This can reduce:
- APK/AAB or asset-pack size.
- GPU texture memory consumption.
- Memory bandwidth and cache pressure.
- Asset upload volume and, often, loading latency.

The benefit depends on format, content, hardware, mip policy, and implementation. Compression is not free: lossy formats introduce artifacts, compressor choices affect quality and cook time, and unsupported formats require another representation or a conversion path.

### 2.2 Block compression

Most Android GPU texture formats in this guide encode fixed-size pixel blocks. For example:
- ETC2 RGB8 uses 4x4 texel blocks with 8 bytes per block.
- ETC2 RGBA8 uses 4x4 texel blocks with 16 bytes per block.
- ASTC uses 128-bit blocks with selectable footprints such as 4x4, 5x5, 6x6, 8x8, 10x10, and 12x12 for LDR profiles.

For a block-compressed 2D texture, an approximate level size is:

```text
blocksX = ceil(width / blockWidth)
blocksY = ceil(height / blockHeight)
levelBytes = blocksX * blocksY * bytesPerBlock
```

The exact format definition determines block dimensions, bytes, channel interpretation, and supported features. Mip levels must be calculated independently because small dimensions still occupy at least one encoded block in each dimension.

Do not estimate compressed size by multiplying the source image bytes by a guessed ratio. Calculate from the actual format and mip layout, then verify the produced file/container.

### 2.3 Compression is semantic

A texture is not merely an image. Its meaning determines the correct compression and sampling configuration.

Examples:
- Base color/albedo: usually sRGB color data.
- Emissive color: usually sRGB color data.
- Normal maps: linear vector data, not sRGB; quality of directional information matters.
- Roughness/metallic/occlusion: linear scalar channels, often packed.
- Height/displacement: linear scalar data; precision may matter more than size.
- UI/font masks: alpha edges and fine details need careful treatment.
- Lightmaps: color-space and HDR requirements depend on the lighting pipeline.
- Environment maps: cube layout, seams, mip filtering, and HDR support matter.
- Lookup tables: data textures, generally linear and often not suitable for lossy compression.

The importer must require or infer a texture semantic, then let the user confirm ambiguous cases. Guessing sRGB or normal-map behavior from file extension alone is unacceptable.

## 3. Android GPU format landscape

### 3.1 ASTC

Adaptive Scalable Texture Compression is a flexible family of block-compressed formats with selectable block footprints. It is a strong primary choice for modern Android devices when the GPU exposes the required ASTC features.

Strengths:
- Many block-size choices trade quality against memory and package size.
- Supports LDR texture content and alpha in the relevant ASTC LDR formats.
- Useful across a wide range of texture semantics when encoded with the correct profile and channel behavior.
- Often provides a favorable quality/size balance.

Important constraints:
- ASTC support must be queried on the actual device/API path.
- ASTC LDR and ASTC HDR are distinct capability concerns. Do not infer HDR support from LDR support.
- A format supported by one API/backend is not automatically available to another backend.
- The chosen block footprint affects quality; one global footprint is rarely optimal for every asset.
- ASTC decode hardware does not remove the need for correct mip generation, color-space metadata, or texture sampling configuration.

Common starting points, not universal mandates:
- 4x4: highest common ASTC LDR quality, larger output.
- 5x5 or 6x6: balanced quality and size for many hero/base-color textures.
- 8x8: smaller output for less sensitive surfaces after visual review.
- 10x10 or 12x12: aggressive compression for suitable low-detail assets, not a blanket setting.

Select footprints through content-specific quality tests on target devices.

### 3.2 ETC2 and EAC

ETC2/EAC is the broadly compatible Android fallback family for modern devices.

Common variants include:
- ETC2 RGB8: RGB color, no alpha channel.
- ETC2 RGB8A1: punch-through alpha use cases.
- ETC2 RGBA8: full alpha channel.
- EAC R11: one-channel unsigned/signed scalar data.
- EAC RG11: two-channel scalar data, useful for selected normal/data workflows.

OpenGL ES 3.0 guarantees ETC2/EAC support. For Vulkan, query the relevant physical-device format features and enabled format-compression capabilities rather than assuming that an OpenGL ES guarantee substitutes for Vulkan feature discovery.

ETC2 is a practical default/fallback for a broad Android device set, but it is not the only compatibility policy. Very old devices that cannot provide GLES 3.0 may require ETC1 or a separately defined uncompressed fallback, if those devices are in the product's support matrix.

### 3.3 ETC1

ETC1 is a legacy RGB-only format and does not encode alpha in the same texture block format. It can remain relevant for explicitly supported legacy devices or constrained deployment targets.

If ETC1 is supported:
- Define how alpha is represented (for example, a paired alpha texture) and how the shader samples it.
- Account for the extra texture fetch, memory, and synchronization/streaming behavior.
- Validate all material/shader permutations.
- Do not silently discard alpha.
- Do not make ETC1 the default for modern Android without a compatibility requirement.

### 3.4 Formats not to assume

- **PVRTC:** primarily associated with PowerVR/iOS ecosystems; not a universal Android fallback.
- **BCn/S3TC/DXT:** common on desktop GPUs and relevant to some desktop distribution targets, but not a universal Android mobile format.
- **ASTC HDR:** separate from ASTC LDR; query and test explicitly.
- Vendor-specific formats/extensions: require a device capability policy and tested fallback.

A format list in a tool's UI is not proof that the current device supports it.

## 4. Texture toolchain and responsibilities

GPlatform should treat compression tools as a versioned host-side toolchain, not as runtime libraries to ship in the APK.

### 4.1 Tool categories

| Tool/category | Role | Integration policy |
|---|---|---|
| ASTC Encoder (astcenc) | ASTC block encoding and quality modes | Pin version, executable hash, profile, footprint, and options |
| ETC/EAC encoder | ETC2/EAC encoding | Select a maintained encoder with verified format conformance |
| KTX-Software | KTX/KTX2 creation, inspection, validation, mip/container workflows | Pin tool version and supported commands |
| Basis Universal | Universal texture encoding/transcoding workflows, commonly through KTX2 | Treat transcoding target and runtime decoder support as explicit |
| Image import/processing library | Decode source images, normalize channels, resize, generate mip inputs | Validate color management and deterministic behavior |
| Image quality metrics | Compare decoded output with reference | Combine metrics with human visual review |
| Container validator | Inspect headers, levels, offsets, format metadata | Reject malformed or inconsistent output |

The exact tool selection must be verified against current upstream releases, supported platforms, licensing, command-line behavior, and GPlatform's supported host operating systems before implementation. Do not download arbitrary binaries at build time without integrity verification.

### 4.2 Host tools versus runtime components

Host-side encoders run during AssetCooking on the developer/build machine. They must not be packaged in the Android app.

Runtime components may include:
- KTX2/container reader if the engine loads KTX2 at runtime.
- Basis transcoder if the product deliberately ships universal textures for runtime transcode.
- Vulkan/OpenGL ES texture upload and format-selection code.
- Asset metadata and fallback selection logic.

A cook-time ASTC/ETC2 pipeline that outputs GPU-native blocks may need no runtime image transcoder. A KTX2/Basis workflow may need a runtime transcoder if the shipped payload is a universal intermediate rather than a final GPU-specific format. Make this distinction explicit in the asset format contract.

## 5. GPlatform architecture

```text
Editor / Asset Import UI
        |
        v
Texture Source Registry + Semantic Metadata
        |
        v
Level 2 AssetCooking
  |-- Source validation / color management
  |-- Mip generation
  |-- Format policy and capability profiles
  |-- ASTC / ETC2 / EAC / optional ETC1 encoders
  |-- KTX2/container writer
  |-- Quality and binary validators
  |-- Content-addressed cook cache
  |-- Variant manifest and reports
        |
        v
Android Export / Packaging
  |-- APK/AAB or Play Asset Delivery packs
  |-- Texture Compression Format Targeting
  |-- Default/fallback variant
  |-- Asset index and hashes
        |
        v
Level 6 Asset Runtime / Level 5 Renderer
  |-- Device capability discovery
  |-- Variant selection
  |-- Container parse and upload
  |-- Vulkan or OpenGL ES texture creation
  |-- Mip/sampler/material binding
        |
        v
GPU texture sampling
```

### 5.1 Level 2 ownership

Level 2 owns:
- Import and semantic metadata.
- Source validation.
- Cooking profiles and toolchain resolution.
- Compression and mip generation.
- Output container creation.
- Validation and cache.
- Android texture variant packaging.
- Build manifest and diagnostics.

### 5.2 Level 5 ownership

Level 5 owns:
- Querying graphics API capabilities.
- Mapping engine texture formats to Vulkan/GL formats.
- Creating GPU images/textures.
- Uploading blocks with correct layout/offset/row rules.
- Sampler and mip state.
- Resource lifetime and memory accounting.
- Fallback behavior when a variant is unavailable.

Level 5 must not silently reinterpret an unsupported compressed payload as an uncompressed image without a controlled decode path and memory budget.

### 5.3 Level 6 ownership

Level 6 owns:
- Runtime asset request lifecycle.
- Async loading and cancellation.
- Scene transitions and resource residency.
- Background/foreground behavior.
- Device loss/recreation coordination.
- Startup and loading-screen sequencing.

### 5.4 Level 10 ownership

Level 10 should expose:
- Texture import semantic settings.
- Android compression profile selection.
- Per-texture override and quality preview.
- Estimated memory/package-size effects.
- Device family and fallback policy.
- Cook diagnostics and quality warnings.
- Unsupported texture formats and missing fallbacks.

The UI must show the actual selected format and the reason it was selected.

## 6. Source import contract

Each imported texture should carry explicit metadata. A proposed logical schema:

```json
{
  "schemaVersion": 1,
  "assetId": "texture.character.hero.albedo",
  "source": {
    "uri": "Assets/Characters/Hero/albedo.png",
    "contentHash": "<sha256>",
    "width": 2048,
    "height": 2048,
    "channels": 4,
    "bitDepth": 8
  },
  "semantic": "base-color",
  "colorSpace": "sRGB",
  "alphaMode": "straight",
  "normalEncoding": null,
  "mipPolicy": "generate",
  "streamingClass": "resident",
  "androidProfile": "android-mobile-balanced"
}
```

This is illustrative. Reuse GPlatform's canonical asset metadata schema if one exists. Do not create a parallel metadata format without first inspecting existing AssetCooking contracts.

Required source checks:
- File decodes successfully.
- Dimensions are non-zero and within configured limits.
- Channel count and bit depth are supported.
- Color profile is recognized or handled under a documented policy.
- Alpha semantics are known.
- Semantic and color space are compatible.
- Source hash is stable.
- Unsupported/corrupt files fail with actionable diagnostics.

## 7. Color space, alpha, and channel correctness

### 7.1 sRGB versus linear

Base color and emissive textures commonly represent color and should be sampled through an sRGB-capable format/view when the graphics API and format support it. Normal, roughness, metallic, occlusion, masks, and lookup data are generally linear.

Do not compress a normal map as though it were sRGB color. Do not convert scalar data through a color transform. The cooker must preserve semantic metadata into the runtime format/view configuration.

For Vulkan, distinguish the image's storage format from the view's interpretation where legal. For OpenGL ES, use the correct internal format and texture upload path. A container's color-space metadata must agree with the selected GPU format.

### 7.2 Alpha handling

Define whether alpha is:
- Opaque.
- Straight/unassociated.
- Premultiplied.
- Mask/cutout.
- Coverage data.

For cutout textures, mip generation must preserve useful alpha coverage; naive averaging can make foliage or fences disappear at distance. Alpha-coverage preservation should be a named mip policy with test images and shader thresholds.

Do not premultiply alpha unless the material/shader blend contract expects it. Compression may create edge artifacts around transparent pixels; edge dilation and transparent RGB handling may be needed before encoding.

### 7.3 Channel packing

Packing roughness, metallic, AO, or masks into RGBA can reduce texture count and sampling overhead, but only if:
- Shader channel mapping is explicit.
- All packed channels share a compatible compression policy.
- The texture's color space is linear.
- Mip generation is appropriate for each signal.
- No channel is accidentally swizzled or discarded by a format conversion.

For normal maps, choose an encoding and reconstruction contract (for example, two-channel reconstruction) and test the resulting angular error on representative surfaces.

## 8. Mipmap generation

Mipmaps are a core part of texture cooking, not an optional afterthought.

### 8.1 Why mips matter

Mip levels reduce aliasing and texture bandwidth when surfaces are viewed at a distance or oblique angle. They also change memory use and quality. A full mip chain for a conventional 2D texture adds approximately one third to the base-level texel storage before block-rounding effects.

### 8.2 Generate from high-quality source

Preferred sequence:
1. Decode source at its original precision.
2. Apply semantic-aware filtering.
3. Generate the mip chain in the correct color space.
4. Apply alpha-coverage or normal renormalization policies where needed.
5. Encode each mip level in the chosen GPU format.
6. Validate dimensions, level count, and block payload sizes.

Do not repeatedly resize already compressed images to generate lower mips. Use the highest-quality available source.

### 8.3 Semantic-aware filtering

- sRGB color: filter in linear-light space, then encode according to the target color format.
- Normal maps: average vectors in the correct space and renormalize.
- Alpha-tested foliage: preserve coverage around the material cutoff.
- Roughness: use a filtering policy that avoids physically implausible distant material changes.
- Height maps: preserve the feature scale required by the shader.
- UI/text: consider sharpness and avoid mip generation where it harms readability.
- Cubemaps: use seam-aware filtering across faces.

### 8.4 Mip validation

For every cooked texture verify:
- Expected mip count.
- Correct dimensions per level.
- No missing or duplicate levels.
- Correct block byte count for each level.
- Correct container offsets and alignment.
- Correct alpha and color-space metadata.
- No visible seams or unexpected color shifts in preview.

## 9. Compression profile design

Do not expose only a single global “ASTC” checkbox. Use named profiles and per-asset overrides.

### 9.1 Example profiles

| Profile | Primary variant | Fallback | Typical purpose |
|---|---|---|---|
| Android High Quality | ASTC 4x4 or content-selected footprint | ETC2/EAC | High-detail supported devices |
| Android Balanced | ASTC 6x6 or 8x8 by semantic | ETC2/EAC | General mobile target |
| Android Broad Compatibility | ETC2/EAC | Explicit legacy path if required | Wide modern GLES3/Vulkan support |
| Android Legacy | ETC1 only if product support requires it | Deliberate uncompressed/alternate path | Selected old devices |
| Universal Runtime | KTX2/Basis payload | Runtime transcode target | Broad device set with runtime transcode cost |

These are policy examples, not universal device requirements. GPlatform must derive its actual supported profiles from the product's device matrix and graphics backend support.

### 9.2 Per-semantic starting policy

| Semantic | Starting format policy | Key review criterion |
|---|---|---|
| Base color opaque | ASTC LDR / ETC2 RGB | Color gradients and texture detail |
| Base color with alpha | ASTC LDR / ETC2 RGBA | Edge halos and alpha fidelity |
| Normal | ASTC or EAC/ETC2 channel strategy | Normal angular error and specular stability |
| ORM packed data | ASTC/EAC/ETC2 linear | Channel preservation and material response |
| UI/font | Lossless or carefully selected compressed format | Edge crispness and halos |
| Lightmap | Depends on HDR/precision pipeline | Banding and lighting accuracy |
| HDR environment | Explicit HDR-capable representation | Range, precision, and GPU support |
| Lookup/data texture | Lossless or precision-preserving | Exact numeric meaning |

A profile must be able to reject lossy compression for assets where it breaks the rendering contract.

### 9.3 ASTC footprint policy

Block footprint should be configurable per semantic and quality tier. For each candidate:
- Encode representative assets.
- Decode the compressed output for comparison.
- Inspect high-contrast edges, gradients, text, alpha, normal maps, and distant mips.
- Measure actual bytes including all mip levels.
- Test on representative GPU vendors.
- Record the selected footprint and rationale.

Avoid blanket claims that a larger ASTC block is always acceptable because it has a better compression ratio.

## 10. Encoder execution and tool governance

### 10.1 Tool resolver

Level 2 should provide a Texture Compression Toolchain Resolver that:
- Locates approved host tools.
- Checks version and executable hash.
- Verifies host OS and architecture.
- Validates license/redistribution policy.
- Runs a small known-input self-test.
- Captures stdout/stderr and exit code.
- Rejects unapproved or incompatible versions.
- Reports a clear remediation path.

Do not assume Android SDK Build Tools or Android Studio automatically includes a production ASTC/ETC2 encoder. The texture encoder toolchain is a separate dependency.

### 10.2 Deterministic command construction

The cooker should build argument arrays rather than shell-concatenated strings. It must:
- Use absolute resolved tool paths.
- Pass explicit format, profile, footprint, quality, and mip policy.
- Avoid ambient environment-dependent options.
- Capture exact command/version in cook metadata.
- Set a timeout and cancellation behavior.
- Write to a temporary output, validate, then atomically publish to cache.
- Never overwrite source assets.

### 10.3 Reproducibility

A cook key should include:
- Source content hash.
- Semantic and color-space metadata.
- Alpha mode and channel mapping.
- Resize and mip-generation algorithm/version.
- Target platform/profile.
- GPU format and ASTC footprint or ETC variant.
- Encoder name, version, binary hash, and options.
- Container format/version.
- Any normal/alpha-specific processing parameters.

If any input changes, invalidate the affected output. A cache keyed only by source filename or timestamp is incorrect.

### 10.4 Parallelism and resource limits

Texture encoding is CPU- and memory-intensive. The job scheduler should:
- Bound concurrent encoder processes.
- Estimate memory use per input.
- Support cancellation and resumable job queues.
- Prioritize interactive preview versus full release cooking.
- Avoid starving other AssetCooking tasks.
- Record per-texture duration and throughput.
- Keep deterministic output ordering and stable manifests.

## 11. KTX and KTX2 container strategy

KTX2 can carry texture data and metadata in a defined container. It is useful for storing GPU-oriented texture payloads and mip levels in a structured form.

The pipeline must decide whether to:
1. Store final ASTC/ETC2 GPU-native blocks in KTX2, or
2. Store a universal/transcodable representation such as a Basis Universal payload and transcode at runtime, or
3. Use a GPlatform-specific cooked container with equivalent validated metadata and payload rules.

These approaches are not interchangeable.

### 11.1 GPU-native KTX2 payload

Advantages:
- No runtime block-format transcode is needed when the device supports the encoded format.
- Predictable GPU upload path.
- Can package multiple platform variants separately.

Requirements:
- Validate VkFormat/DFD and color model consistency.
- Validate level index and byte ranges.
- Validate dimensions, layers, faces, and mip count.
- Validate supercompression scheme and payload decoding requirements.
- Ensure the runtime upload code understands the exact KTX2 representation.

### 11.2 Basis Universal / universal payload

A universal texture payload may be transcoded at runtime to a supported GPU format. This can reduce the need to ship many pre-encoded variants, but it adds:
- Runtime CPU work.
- Additional memory during transcode.
- Decoder/transcoder code and maintenance.
- More complex loading and cancellation behavior.
- A need to choose target format from runtime capabilities.
- Potential startup/streaming latency.

Do not confuse KTX2 supercompression with GPU-native texture compression. A Zstd-supercompressed payload is not automatically directly sampleable by the GPU. The runtime must decode/transcode it before upload.

### 11.3 Container validation

Validate:
- Magic/version and header fields.
- Dimensions and level count.
- Layer/face counts.
- Format and color metadata.
- Level offsets, lengths, and alignment.
- Supercompression scheme.
- No integer overflow when computing ranges.
- No out-of-file offsets or overlapping invalid ranges.
- Maximum allocation and dimension limits.
- Hash/signature where required by the asset pipeline.

Treat imported containers as untrusted input. Avoid memory allocation based solely on unchecked header dimensions.

## 12. Vulkan runtime integration

### 12.1 Query capabilities

At physical-device selection, inspect the Vulkan format features for the exact compressed formats the renderer intends to use. Also inspect the relevant compression feature support exposed by the physical device and API version.

Typical capability categories include:
- ASTC LDR.
- ETC2.
- BC formats if targeting a desktop-like GPU.
- Additional format properties for sampled image use, transfer, filtering, and other required operations.

Use the Vulkan API's physical-device feature/property queries and per-format image-format support checks as appropriate. Do not rely on GPU vendor strings or a static device model table as the sole capability source.

### 12.2 Create image resources correctly

For a compressed texture:
- Select the exact VkFormat matching the cooked payload.
- Verify optimal tiling and sampled-image support.
- Create image dimensions, mip levels, array layers, and usage flags correctly.
- Allocate/bind memory through the renderer's allocator.
- Upload compressed block data with valid buffer-image copy regions and offsets.
- Respect block extent and buffer offset requirements.
- Transition image layouts using correct synchronization.
- Create views with the correct format and subresource range.
- Configure sampler mip range and filtering consistently.

Compressed payload bytes are not ordinary RGBA texels. Do not calculate copy sizes or row pitches using width times bytes-per-pixel.

### 12.3 Fallback selection

At runtime:
1. Read the asset's variant manifest.
2. Query the active physical device's supported formats.
3. Filter variants by backend, format features, and semantic constraints.
4. Select the highest-priority compatible variant.
5. Verify payload and hash before upload.
6. If no GPU-native variant is available, use only an explicitly permitted transcode/decode fallback.
7. Report the chosen variant and fallback reason.

A missing format must not cause a black texture, undefined sampling, or a silent huge uncompressed allocation.

### 12.4 Device loss and recreation

On device loss or renderer recreation:
- Retain source/cooked asset identity and variant metadata.
- Re-query capabilities for the recreated device.
- Recreate images from the selected compatible representation.
- Cancel stale uploads from the old device generation.
- Avoid reusing VkImage handles or allocations across device generations.

## 13. OpenGL ES runtime integration

### 13.1 Capability discovery

At context creation, query:
- GL version.
- Extension strings.
- ETC2 availability through the GLES version contract.
- ASTC extension support such as `GL_KHR_texture_compression_astc_ldr`.
- Other supported compressed texture extensions only if the product explicitly targets them.

Use actual context capability results. Do not assume that a device's Vulkan ASTC support proves ASTC support in its GLES driver, or vice versa.

### 13.2 Upload and sampling

For block-compressed formats:
- Use the correct compressed internal format.
- Supply each mip level with the correct compressed byte count.
- Respect API-specific upload rules.
- Configure texture base/max levels and sampler state.
- Validate array/cube target behavior.
- Keep color-space and shader expectations consistent.

### 13.3 GLES fallback

If a texture variant is not supported:
- Select a packaged supported variant.
- Or use an explicit runtime transcode/decode path with a memory/time budget.
- Otherwise fail the asset load with a diagnostic and safe material fallback.

Do not call an unsupported compressed format and assume the driver will convert it.

## 14. Android App Bundle and delivery strategy

### 14.1 Multiple texture variants

To support heterogeneous GPUs, GPlatform may cook multiple variants, for example:
- ASTC for compatible devices.
- ETC2 as broad modern fallback.
- ETC1 only for a declared legacy target.
- S3TC/BCn for a separate desktop distribution target where appropriate.

Shipping every variant in every APK wastes download/storage space. AAB delivery and Play Asset Delivery Texture Compression Format Targeting can select a suitable texture format for supported Play distribution workflows.

### 14.2 Texture Compression Format Targeting

Google Play supports texture-compression targeting using asset-pack directory naming conventions such as:
- `#tcf_astc`
- `#tcf_etc2`
- `#tcf_etc1`
- Other documented suffixes for formats supported by the Play delivery system.

A default texture directory without a format suffix is required as a fallback in the documented packaging workflow. Google Play uses device graphics capability information to select a compatible variant according to its serving rules.

Important:
- Verify the current Play Asset Delivery and App Bundle requirements before implementing.
- Keep a default format that covers the declared device support matrix.
- Ensure all variants contain equivalent logical assets and matching asset IDs.
- Do not rely on Play targeting for local APK sideloading or non-Play distribution.
- Test generated device-specific APK sets with bundletool/local testing where applicable.
- Validate on actual supported device configurations.
- Do not assume the same targeting behavior applies to arbitrary asset-pack delivery outside the documented Play flow.

### 14.3 APK and alternate distribution

For direct APK, enterprise, OEM, or third-party distribution, GPlatform must define how the correct texture variant is selected:
- Build separate APKs per texture profile, or
- Include multiple variants and choose at runtime, or
- Ship a universal payload and transcode at runtime.

The choice affects package size, storage, startup cost, and complexity. Document the selected distribution mode in the export report.

## 15. Asset manifest and variant contract

A proposed logical manifest:

```json
{
  "schemaVersion": 1,
  "assetId": "texture.environment.rock.albedo",
  "semantic": "base-color",
  "colorSpace": "sRGB",
  "mipLevels": 12,
  "variants": [
    {
      "platform": "android",
      "backend": "vulkan",
      "format": "ASTC_6x6_UNORM_BLOCK",
      "footprint": "6x6",
      "container": "KTX2",
      "path": "textures/rock_albedo_astc.ktx2",
      "sha256": "<hash>",
      "priority": 100
    },
    {
      "platform": "android",
      "backend": "vulkan-or-gles3",
      "format": "ETC2_RGBA8",
      "container": "KTX2",
      "path": "textures/rock_albedo_etc2.ktx2",
      "sha256": "<hash>",
      "priority": 50
    }
  ],
  "fallbackPolicy": "require-compatible-gpu-format"
}
```

This is an example contract, not a claim about an existing GPlatform schema. Reuse or extend the canonical AssetCooking manifest after repository inspection.

Manifest validation must detect:
- Duplicate variant keys.
- Missing required fallback.
- Variant references to absent files.
- Hash mismatch.
- Inconsistent semantic/color metadata.
- Incompatible backend/format declaration.
- Different logical mip counts without an explicit policy.
- Unused or orphaned cooked files.
- Asset IDs that collide across bundles.

## 16. Quality assurance and image comparison

### 16.1 Objective metrics

Compare decoded compressed output with the source/reference using metrics appropriate to the content:
- PSNR for broad signal differences.
- SSIM/MS-SSIM for structural similarity.
- Perceptual metrics where suitable.
- Normal-map angular error for vector data.
- Alpha coverage deviation for cutout content.
- Channel-specific error for packed material maps.

No single metric is sufficient. A good PSNR score can still hide visible block artifacts, banding, edge halos, or specular instability.

### 16.2 Visual review set

Build a permanent golden texture corpus covering:
- Smooth gradients.
- High-frequency detail.
- Text and thin lines.
- Alpha foliage and fences.
- Skin and faces.
- Normal maps under moving specular light.
- Roughness/metallic packed maps.
- UI icons and fonts.
- HDR/lightmap content if supported.
- Cubemap seams.
- Very small and non-power-of-two dimensions.

Review output at native scale, magnified scale, and in representative 3D materials at multiple viewing distances.

### 16.3 GPU sampling tests

A CPU-side decoder validating a file does not prove the GPU can sample it correctly.

On physical devices:
- Create a texture from each supported format.
- Sample all relevant mip levels.
- Render known test patterns.
- Verify alpha, sRGB, channel swizzles, and normal reconstruction.
- Test minification/magnification and anisotropy where used.
- Compare Vulkan and GLES results within documented tolerances.
- Capture validation/debug output.
- Verify unsupported formats select a valid fallback.

### 16.4 Cook correctness tests

- Deterministic output for identical inputs and locked tools.
- Correct mip count and block payload sizes.
- Valid KTX2/container metadata.
- Correct color space and semantic.
- Correct alpha mode.
- Correct normal-map processing.
- Correct variant manifest.
- Hash integrity.
- No source mutation.
- Cache hit/miss correctness.
- Cancellation and partial output cleanup.

## 17. Performance, memory, and package-size budgets

### 17.1 Measure the whole pipeline

Record:
- Source bytes.
- Encoded bytes per format and mip chain.
- Compression ratio.
- Encoder time.
- Peak host memory.
- Runtime transcode time if applicable.
- Upload bytes and duration.
- GPU memory estimate/accounting.
- Asset load latency.
- Package/asset-pack size.
- Quality metrics and review status.

A smaller file is not automatically a better result if runtime transcode cost, memory spikes, or visual artifacts increase.

### 17.2 Memory model

GPU texture memory depends on:
- Encoded block dimensions and bytes per block.
- All mip levels.
- Array layers and cube faces.
- Alignment and allocation granularity.
- Driver allocation behavior.
- Additional staging and temporary buffers.

The runtime report should distinguish:
- Compressed payload bytes on disk.
- Upload/staging bytes.
- GPU image allocation estimate.
- CPU-side decoded/transcoded memory.
- Driver-reported/engine-accounted memory where available.

Do not report the APK asset size as GPU memory usage.

### 17.3 Streaming and residency

Large games should stream texture assets based on scene visibility, distance, priority, and memory budget. Compression reduces the payload and GPU storage but does not eliminate:
- IO scheduling.
- Container parsing.
- Upload synchronization.
- Residency tracking.
- Eviction and reload behavior.

Avoid decompressing a full high-resolution texture into CPU RAM before upload when the target GPU can sample the compressed blocks directly.

## 18. Interaction with the rest of the Android toolchain

### 18.1 Android Studio

Android Studio is the IDE used to inspect the generated Android project, Gradle tasks, build output, Logcat, and profiler sessions. It is not the texture encoder and does not decide the GPU format by itself.

Expose Gradle tasks or generated scripts that invoke the Level 2 cooking outputs in a reproducible way. Keep host encoder paths resolved by the GPlatform toolchain system rather than hard-coded in Android Studio project files.

### 18.2 Gradle and AGP

Gradle/AGP package cooked assets and configure asset packs. They should not re-encode textures unpredictably during every Android build unless that behavior is explicitly designed and versioned.

Preferred separation:
1. AssetCooking produces immutable cooked texture artifacts and manifest.
2. Android export stages selected variants into the generated project/asset packs.
3. Gradle packages them.
4. Packaging validation confirms the expected variants and fallback are present.

### 18.3 SDK/NDK/CMake

Texture encoding is generally host-side and separate from NDK compilation. CMake/NDK may compile a runtime KTX/Basis decoder if required, but only if the selected asset strategy needs it. Avoid adding a runtime transcoder just because a host-side KTX tool is used.

### 18.4 ADB and Android Emulator

ADB is used to install, launch, inspect logs, and collect runtime diagnostics. Emulator testing can validate basic loading and fallback logic, but physical GPU coverage is mandatory for hardware-specific compression formats and driver behavior.

### 18.5 Android Studio Profiler and AGI

- Android Studio Profiler: CPU, process memory, and supported power/system analysis.
- Android GPU Inspector: GPU frame timing and GPU workload analysis.
- Texture pipeline metrics: cook time, output bytes, upload time, and engine texture residency.
- Vulkan Validation Layers: API correctness and resource/synchronization diagnostics.

Use the tools together. A texture compression change can reduce bandwidth or memory, but only a controlled benchmark can demonstrate an actual frame-time or power improvement.

## 19. Security, licensing, and supply chain

Texture tools are executable build dependencies and must be governed accordingly.

Requirements:
- Pin tool versions and cryptographic hashes.
- Verify downloads from trusted upstream release channels.
- Review license obligations and redistribution terms.
- Keep tool binaries outside the Git repository unless project policy explicitly permits vendoring.
- Do not execute tools from untrusted asset directories.
- Sanitize filenames and arguments.
- Use bounded output paths and reject path traversal.
- Apply process timeouts and resource limits.
- Treat source images and KTX containers as untrusted input.
- Keep logs free of private absolute paths where reports are shared.
- Record tool provenance in build artifacts.
- Update tools through reviewed compatibility changes, not floating latest downloads.

## 20. Failure handling and diagnostics

| Failure | Likely cause | Required behavior |
|---|---|---|
| Encoder missing | Toolchain not installed or path invalid | Block affected cook with resolver guidance |
| Encoder version/hash mismatch | Unapproved tool | Reject or require explicit approved update |
| Unsupported source image | Decoder or source format limitation | Report asset path and supported input requirements |
| Unknown semantic | Missing metadata | Request user classification or apply reviewed project default |
| ASTC unsupported | Device lacks feature | Select ETC2 or configured fallback |
| ETC2 unavailable | Legacy API/device | Use declared legacy fallback or fail compatibility gate |
| Vulkan format unsupported | Physical-device format feature absent | Reject variant and select compatible payload |
| GLES extension missing | Context lacks format extension | Select fallback; never issue unsupported upload |
| KTX2 malformed | Corrupt/untrusted container | Reject before allocation/upload |
| Mip payload mismatch | Cooker/container bug | Fail cook and preserve diagnostic artifact |
| Visible alpha halos | Wrong alpha preprocessing or compression | Re-cook with semantic-specific alpha policy |
| Normal-map lighting artifacts | sRGB misuse, bad filtering, excessive compression | Re-cook and run normal angular-error review |
| Runtime memory spike | CPU fallback decode or duplicate variants | Use GPU-native variant or budgeted streaming |
| AAB delivers wrong format | Directory suffix/default/asset-pack configuration error | Inspect generated device-specific APK set |
| Texture black/magenta | Missing variant, failed upload, shader mismatch | Log asset ID, selected format, backend, and failure code |
| Cook cache stale | Incomplete cache key | Invalidate and fix key contract |

Diagnostics should include asset ID, source hash, target profile, selected format, encoder version, output hash, device/backend capability, and fallback reason.

## 21. Test strategy

### 21.1 Unit tests

- Format size calculations for odd dimensions and tiny mips.
- ASTC/ETC2/EAC metadata mapping.
- Semantic/color-space validation.
- Alpha-mode policy.
- Mip dimension and byte-size calculations.
- Cache key completeness.
- Manifest parser and duplicate detection.
- KTX2 range/offset validation.
- Fallback selection decision table.
- Path sanitization and tool invocation construction.

### 21.2 Integration tests

- Run encoders on the golden texture corpus.
- Validate output with independent container/format inspection tools.
- Package variants into generated Android project and asset packs.
- Build APK and AAB.
- Generate device-specific APK sets using supported bundletool workflow.
- Install and run on devices with ASTC and ETC2 support.
- Test unsupported-format fallback.
- Test Vulkan and GLES separately.
- Test scene unload/reload and memory pressure.
- Confirm no runtime CPU decompression occurs when a compatible GPU-native asset is available.

### 21.3 Device matrix

Include multiple Android GPU families and device tiers. Record:
- Device model and Android build.
- GPU vendor/model and driver version.
- Vulkan API version and queried format support.
- GLES version and extension set.
- Supported ASTC/ETC2/EAC formats.
- Renderer backend.
- Selected texture variant.
- Upload success and visual test result.

Do not claim support for a GPU family based only on a marketing name or one emulator image. Qualify actual devices and driver versions.

## 22. Implementation roadmap

### Phase A - inspect current GPlatform asset architecture
- Inspect AssetCooking source, asset metadata schema, cache, job system, Android exporter, package manifests, Level 5 texture loader, Vulkan/GLES backends, and Level 10 UI.
- Identify existing image decoders, container readers, and compression tools.
- Reuse existing abstractions; do not create duplicate asset registries or caches.
- Establish supported host OS and Android device matrix.

### Phase B - metadata and policy
- Add/extend texture semantic, color space, alpha, mip, and compression profile metadata.
- Define Android format capability profiles and fallback policy.
- Define per-semantic quality defaults and explicit overrides.
- Add schema migration and backward compatibility.

### Phase C - host toolchain and cooking
- Implement tool resolver and version/hash checks.
- Integrate approved ASTC and ETC2/EAC encoders.
- Implement semantic-aware mip generation.
- Implement KTX2 or canonical cooked container output.
- Add deterministic cache keys and atomic output publication.
- Add cook reports and cancellation.

### Phase D - validation and quality
- Add binary/container validation.
- Add golden image corpus and quality metrics.
- Add alpha coverage and normal-map validation.
- Add reproducibility tests.
- Add cook time and size budgets.

### Phase E - runtime capability and upload
- Query Vulkan/GLES capabilities.
- Implement variant selection and manifest consumption.
- Implement compressed upload paths and correct mip/sampler handling.
- Add safe fallback and structured diagnostics.
- Add GPU memory accounting and residency integration.

### Phase F - packaging and distribution
- Integrate AAB/asset-pack texture compression targeting where applicable.
- Define APK and non-Play distribution policy.
- Verify default format coverage.
- Test bundletool device-specific APK outputs and actual installs.

### Phase G - production qualification
- Benchmark cook, package size, memory, upload, and visual quality.
- Qualify multiple physical GPU vendors and tiers.
- Verify Vulkan and GLES behavior.
- Add regression tests and performance baselines.
- Document supported device/format matrix.

## 23. Definition of Done

Texture compression is production-ready only when evidence demonstrates all applicable items:

- [ ] Texture semantics, color space, alpha mode, and mip policy are explicit and validated.
- [ ] Approved encoder toolchain is version-pinned and hash-verified.
- [ ] ASTC and ETC2/EAC outputs are generated correctly for supported profiles.
- [ ] ETC1 is present only if legacy support is explicitly required.
- [ ] Mipmaps are generated with semantic-aware filtering.
- [ ] KTX2/cooked container metadata and payload ranges validate.
- [ ] Cook outputs are deterministic under a locked toolchain.
- [ ] Cache keys include every output-affecting input.
- [ ] Quality metrics and human visual review pass golden corpus thresholds.
- [ ] Vulkan format capabilities are queried at runtime.
- [ ] GLES format capabilities are queried at runtime.
- [ ] Runtime selects only a compatible variant.
- [ ] GPU-native compressed payloads upload without accidental CPU decompression.
- [ ] Unsupported devices use a declared fallback or fail clearly.
- [ ] AAB/Play targeting includes a valid default texture format where used.
- [ ] APK and non-Play delivery modes have explicit variant policy.
- [ ] Device-specific package outputs are tested.
- [ ] Memory, upload, load-time, and package-size metrics are reported accurately.
- [ ] Physical devices across supported GPU families pass rendering tests.
- [ ] Asset manifests, diagnostics, and reports expose selected format and reason.
- [ ] Tool licensing, provenance, privacy, and security requirements are met.

A documentation checklist is not implementation evidence. Each completed item needs code, a validated artifact, a test, or a reproducible device result.

## 24. Common implementation mistakes

1. Treating PNG/JPEG file compression as GPU texture compression.
2. Assuming every Android GPU supports ASTC.
3. Assuming ASTC support in Vulkan proves support in OpenGL ES.
4. Assuming GLES3 ETC2 guarantees Vulkan feature support without querying Vulkan.
5. Choosing one ASTC footprint for every texture.
6. Compressing normal/roughness/metallic data as sRGB.
7. Generating mips from already compressed levels.
8. Ignoring alpha coverage on foliage and cutout textures.
9. Calculating compressed upload sizes as width × height × bytes-per-pixel.
10. Treating KTX2 Zstd supercompression as directly GPU-sampleable.
11. Shipping a universal texture payload without accounting for runtime transcode CPU/RAM.
12. Shipping every texture variant in every APK without a size strategy.
13. Relying on Play targeting without a valid default texture representation.
14. Assuming a texture preview proves the Android driver can sample it.
15. Failing to include encoder version and options in the cook cache key.
16. Updating encoders without visual regression tests.
17. Treating GPU memory as equal to compressed file size.
18. Claiming a performance win from smaller assets without device benchmarking.

## 25. Official references and implementation sources

Re-check upstream documentation and tool releases at implementation time. Format support and distribution requirements can evolve.

- Android Developers - [Optimize textures for Android games](https://developer.android.com/games/optimize/textures)
- Android Developers - [Target texture compression formats in Android App Bundles](https://developer.android.com/guide/playcore/asset-delivery/texture-compression)
- Android Developers - [OpenGL ES and texture compression formats](https://developer.android.com/develop/ui/views/graphics/opengl/about-opengl)
- Khronos - [KTX Specification and KTX-Software](https://github.com/KhronosGroup/KTX-Software)
- Khronos - [Vulkan Specification](https://registry.khronos.org/vulkan/specs/1.3-extensions/html/)
- Arm - [ASTC Developer Guide](https://developer.arm.com/Arm%20Developer%20Community/PDF/ASTC_User_Guide_102162_0430_00_en.pdf)
- Arm - [astcenc](https://github.com/ARM-software/astc-encoder)
- Binomial - [Basis Universal](https://github.com/BinomialLLC/basis_universal)

---

## Final architectural rule

Texture Compression Tools belong primarily to Level 2 AssetCooking, where source images are transformed into deterministic, semantically correct, validated GPU-ready variants. Level 5 must query actual Vulkan/OpenGL ES capabilities and upload only compatible formats. Level 6 coordinates streaming and lifetime, while Level 10 exposes policy and diagnostics. Android packaging must deliver a compatible representation with a valid fallback. Production quality is established only by repeatable cooking, binary and visual validation, correct runtime sampling, package verification, and physical-device qualification across the supported GPU matrix.
