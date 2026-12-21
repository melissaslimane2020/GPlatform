# MaterialCooker

`MaterialCooker` is the Level 2 owner of the cooked, renderer-neutral PBR material artifact. It consumes `AssetImport::CIRPBRMaterial` and emits a versioned JSON document named `GPlatform.MaterialArtifact`. It does not own importers, source files, GPU resources, or renderer-specific descriptor layouts.

## Artifact contract (schema version 1)

- `pbr.baseColor`: RGBA linear factors as represented by CIR; the associated base-color texture is tagged sRGB.
- `pbr.metallic` and `pbr.roughness`: normalized scalar factors; metallic/roughness texture is linear.
- `pbr.emissive`: RGB emission factor; emissive texture is tagged sRGB.
- `pbr.alphaMode`: `OPAQUE`, `MASK`, or `BLEND`; `alphaCutoff` and `opacity` are retained.
- `pbr.doubleSided`: retained as a material rasterization hint.
- `textures[]`: semantic, stable asset reference, color space, UV set and strength for each optional texture slot. Normal and occlusion maps are linear.

Texture references remain asset identifiers/paths supplied by the import contract. MaterialCooker does not resolve them, read external files, or silently rewrite their identity. Resolution and dependency closure remain responsibilities of Level 2 asset-reference/dependency systems.

## Alpha mode

CIR currently exposes opacity and alpha cutoff but not the source format's explicit alpha-mode enum. `MaterialCookOptions::alphaMode` therefore lets the format adapter pass an explicit OPAQUE/MASK/BLEND value. If omitted, the cooker selects BLEND when opacity is below one and OPAQUE otherwise. It does not guess MASK from the default cutoff value.

## Validation and round trip

The cooker rejects non-finite or out-of-range normalized factors, negative/non-finite emissive or texture strength values, empty texture references, unsupported schema versions, and unknown enum strings. `Serialize` and `Deserialize` provide a deterministic versioned JSON round trip. Tests cover all five texture slots, color-space defaults, alpha mode preservation, UV set, round-trip values and invalid input rejection.

## Build ownership

`AssetCooking/CMakeLists.txt` includes this module. The object implementation is folded into `GPlatformRuntime`; the public header remains under this module's `include/` tree. Unit tests are registered through `AssetCooking/tests/CMakeLists.txt` and remain gated by `GPLATFORM_BUILD_TESTS`.
