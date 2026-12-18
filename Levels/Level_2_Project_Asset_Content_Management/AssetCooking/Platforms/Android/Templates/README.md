# Android Export Templates

The Python project generator owns the versioned application template emitted from the validated manifest. Source template logic is kept with the Level 2 Exporter and generated projects are written to a separate output directory.

The generated application uses AndroidX GameActivity and Prefab-provided native glue, a CMake native target, Gradle/AGP configuration, manifest permissions/features, per-ABI jniLibs and staged runtime assets/shaders.

Level 2 may contain only application glue and imported artifact declarations. Runtime implementation belongs to Level 6, renderer implementation to Level 5 and audio implementation to Level 7. Do not copy private headers or implementation sources from those levels into the generated template.

Never include SDK/NDK binaries, generated build folders, signing keys, local.properties or user project assets in the repository.
