# Material System

Level 5 owns the runtime material model and the CPU-to-GPU material ABI. The
system is backend-neutral: it contains no Direct3D, Vulkan, or platform headers.

## Runtime contract

Include `GPlatform/Materials/MaterialSystem.hpp`. `MaterialSystem` validates
PBR material properties, stores materials by stable non-zero 64-bit IDs, tracks
revisions, and produces the canonical `GpuMaterial` upload record.

The material property model currently covers base color, emissive radiance,
metallic, roughness, ambient occlusion, normal scale, alpha cutoff, alpha mode,
double-sided rendering, and unlit shading. Invalid, non-finite, or out-of-range
values are rejected without mutating the existing material.

## GPU ABI v1

`GpuMaterial` is exactly 64 bytes and 16-byte aligned. Its four 16-byte
registers are:

| Byte offset | Field | Meaning |
|---:|---|---|
| 0 | `baseColor` | RGBA base color |
| 16 | `emissiveMetallic` | emissive RGB, metallic |
| 32 | `surface` | roughness, AO, normal scale, alpha cutoff |
| 48 | `metadata` | layout version, flags, alpha mode, reserved |

The first metadata word is the layout version. Flag bits are declared by
`MaterialFlags`. A future incompatible layout must introduce a new version;
consumers must not reinterpret unknown versions.

## Shader Pipeline integration

ShaderPipeline owns reflection production and publishes
`GPlatform/ShaderPipeline/MaterialInterface.hpp`. MaterialSystem validates
the reflected ABI version, layout version, required parameter names, types,
and byte offsets before a material interface is accepted. This keeps reflection
production in ShaderPipeline and material value ownership in Materials.

The current reflection contract expects the four ABI registers above. It does
not claim that every shader compiler/backend already emits this reflection;
backend adapters must populate the contract from real compiler reflection
before runtime binding.

## Build and tests

The owning CMake target is `GPlatformMaterialSystem`; it is registered by the
repository root after `GPlatformShaderPipeline`. With
`-DGPLATFORM_BUILD_TESTS=ON`, CTest registers
`GPlatform.MaterialSystem`, covering PBR packing, layout metadata, revisions,
invalid-value rejection, missing IDs, and shader ABI mismatch detection.
