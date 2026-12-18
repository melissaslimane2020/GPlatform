# Android Shader Pipeline

Owns Android-target shader preparation as part of Level 5 rendering.

The pipeline must associate each shader artifact with renderer backend, shader language/target environment, required device capabilities, source hash, compiler identity/version, and diagnostics. Vulkan and OpenGL ES variants are distinct outputs and must not be mixed.

Offline compilation/caching is preferred where supported. Runtime compilation is an explicit fallback with measurable startup/performance cost. No Direct3D bytecode may be treated as a Vulkan or GLES shader artifact.
