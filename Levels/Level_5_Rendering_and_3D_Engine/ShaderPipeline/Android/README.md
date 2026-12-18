# Android Vulkan Shader Pipeline (Level 5 / Level 2 contract)

This module provides the host-side ahead-of-time path for Vulkan GLSL assets. It is deliberately separate from the Android runtime: `glslc`, `spirv-val`, `spirv-cross`, `spirv-opt`, the Android NDK and Vulkan SDK are never copied into an APK/AAB.

## Ownership and artifact contract

- **Level 5 / ShaderPipeline** owns shader stages, entry points, backend identity, required GPU capabilities and the reflection/interface contract.
- **Level 2 / AssetCooking and Android Exporter** owns host-tool resolution, compilation orchestration, dependency hashing, cache identity, artifact validation and packaging.
- **Level 5 / VulkanBackend** consumes the packaged SPIR-V and metadata. The existing Android backend currently implements device/surface bring-up and clear/present only; this pipeline does not claim that scene submission, descriptor binding or graphics-pipeline creation is implemented.
- **OpenGL ES is a separate backend.** This compiler intentionally rejects `backend: opengles`; GLES source must remain GLSL ES and must not be passed to `glslc` as though it were a Vulkan SPIR-V artifact.

## Locked inputs

`android-shader-toolchain.lock.json` pins the NDK revision and the Vulkan/SPIR-V target baseline. `glslc` is resolved only from that NDK's `shader-tools` directory (or an explicit `GPLATFORM_GLSLC` override). `spirv-val` and `spirv-cross` are resolved from the same NDK tool directory or explicit `GPLATFORM_SPIRV_VAL` / `GPLATFORM_SPIRV_CROSS` paths. If optimization is requested, `GPLATFORM_SPIRV_OPT` must identify an executable `spirv-opt`.

The pipeline never downloads tools, edits PATH, or falls back silently to an arbitrary global compiler. It records each tool's version output and executable SHA-256 in the build report and uses those fingerprints in the content-addressed build key. For external tools, pin the executable versions/hashes in the build-agent image or a reviewed local toolchain deployment policy; a path override alone is not provenance.

## Build manifest

Create a JSON file matching `gplatform-android-shader-build.v1.schema.json`:

```json
{
  "schema": "gplatform.android-shader-build.v1",
  "projectRoot": ".",
  "sourceRevision": "0123456789abcdef0123456789abcdef01234567",
  "includeDirectories": ["Shaders/Common"],
  "variants": [
    {
      "id": "basic_mesh_vertex",
      "backend": "vulkan",
      "source": "Shaders/Vulkan/basic_mesh.vert",
      "stage": "vert",
      "entryPoint": "main",
      "defines": {"QUALITY_TIER": 2},
      "requiredCapabilities": []
    }
  ]
}
```

Paths are relative to `projectRoot`; absolute paths, `..` traversal, symlink escapes, missing includes, duplicate IDs and include cycles are rejected. `sourceHash` includes the root shader and the complete transitive include set. Defines, target environment, stage, entry point, compiler/validator/reflector fingerprints and optimizer identity participate in the build key.

## Run

```sh
python gplatform_android_shader_pipeline.py path/to/shader-build.json \
  --ndk-root "$ANDROID_NDK_ROOT" \
  --output-dir build/android-shaders/vulkan \
  --cache-dir build/shader-cache \
  --output-manifest build/android-shaders/shader-artifacts.json
```

Optional optimization is explicit and is validated again after the optimizer:

```sh
python gplatform_android_shader_pipeline.py path/to/shader-build.json \
  --ndk-root "$ANDROID_NDK_ROOT" \
  --output-dir build/android-shaders/vulkan \
  --cache-dir build/shader-cache --optimize
```

The generated report is consumed automatically by Level 2 manifest composition; do not manually copy shader records. In the Android export profile, set `shaderBuild.report` to `build/android-shaders/shader-artifacts.json` and `shaderBuild.artifactRoot` to `build/android-shaders/vulkan`. Both paths are relative to the profile file and must remain inside the export workspace. The composer verifies the report schema/status, locked NDK revision, Vulkan/SPIR-V target, every artifact path, SHA-256 and byte size, reflection/interface metadata and capability list before replacing the profile's placeholder `shaderArtifacts` and `shaderArtifactsRoot`. Release profiles additionally require the build manifest's `sourceRevision` to match the export profile's source revision. The Android exporter rechecks artifact hashes while packaging and carries the complete reflection/toolchain metadata into the runtime manifest.

## Pipeline guarantees and limits

1. NDK revision is checked against the lock before any compiler runs.
2. Tool executables are invoked as argument arrays with no shell, bounded timeouts and version probes.
3. Includes are resolved recursively inside the declared project root; missing/cyclic/out-of-root includes fail the build.
4. `glslc` receives an explicit Vulkan target environment, SPIR-V version, stage, entry point, include roots and sorted defines.
5. SPIR-V magic/header/size and `spirv-val --target-env` are checked before packaging.
6. Optional `spirv-opt -O` output is revalidated.
7. SPIRV-Cross reflection JSON is parsed and hashed to produce an interface hash.
8. Cache entries are content-addressed and have a digest sidecar; tampered or invalid entries are rejected and rebuilt.
9. Outputs are written atomically. Failed compilation/validation/reflection never publishes a final artifact.
10. The output includes tool versions, tool binary hashes, source/include hashes, target profile, artifact hashes and cache statistics.

The current module compiles Vulkan GLSL to SPIR-V and emits reflection metadata. It does not yet compare reflection against a complete Level 5 descriptor/pipeline ABI registry, nor does it create Vulkan graphics/compute pipelines at runtime. Those remain explicit Level 5 integration gates. A successful shader cook is not proof that a device driver will accept a pipeline or render a playable scene; test on physical Android devices across supported GPU vendors.

## Runtime shader object creation

The Android renderer now exposes an additive GPLATFORM_ANDROID_SHADER_RUNTIME_ABI_V1 C ABI:

- gplatform_android_renderer_create_vulkan_shader_module validates SPIR-V header/size, checks the declared Vulkan target against the selected physical device API version, and creates an owned VkShaderModule. The returned 64-bit token is an engine handle, not a raw Vulkan handle. Destroy it with gplatform_android_renderer_destroy_vulkan_shader_module; backend shutdown releases remaining modules before destroying the device.
- gplatform_android_renderer_create_gles_program verifies each supplied source SHA-256, compiles a vertex and fragment GLSL ES source using the active GLES context, links a program, and returns bounded compiler/linker diagnostics. It returns a stable 64-bit engine token rather than exposing a recyclable GLuint; destroy the token with gplatform_android_renderer_destroy_gles_program. Backend shutdown releases owned programs before destroying the EGL context.

These calls are loading/initialization operations, not frame operations. The caller must serialize them with rendering and surface/context lifecycle on the renderer/context-owning thread. The GLES source cooker only performs safe include expansion and source-policy checks; the GLES driver remains the authority for compile/link correctness. The Vulkan function creates a shader module only: graphics/compute pipeline layouts, descriptors, render passes, vertex input, pipeline cache, and scene submission are not implemented by this API. A capability-aware variant selector is now available in AndroidShaderVariantSelector.hpp. The versioned Level 5 Shader ABI registry, runtime manifest parser, selected-variant asset loading and scene/pipeline integration remain outstanding; callers must not treat module creation as pipeline readiness.

The Level 5 header-only AndroidShaderVariantSelector currently selects Vulkan variants only. It checks API/target compatibility, SPIR-V version, required capabilities, engine Shader ABI version and the reflected interface SHA-256 before choosing the first compatible candidate in caller-defined preference order. It fails closed for GLES variants because a normalized GLES driver-reflection-to-Level-5-ABI comparison is not yet implemented. The expected Vulkan interface hash must come from the renderer-owned ABI contract; the selector does not infer resource layouts from filenames.
