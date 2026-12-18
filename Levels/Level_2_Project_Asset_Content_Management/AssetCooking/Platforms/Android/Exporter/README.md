# Android Exporter (Level 2)

The host-side generator extends the existing AssetCooking owner. It is not a second asset registry, cooker, runtime, renderer or editor.

## Executable components

- python/compose_android_export_manifest.py: converts the existing Level 2 gplatform.export-manifest.v1 output plus a versioned Android profile into gplatform.android-export.v1. It preserves the Level 2 dependency closure, calculates its canonical digest, and fingerprints Project.gproj plus all packaged Scene/Timeline documents.
- python/gplatform_android_exporter.py: validates the versioned export manifest, verifies SHA-256/byte sizes, rejects path traversal and ABI-map mismatches, stages a standalone Gradle application project atomically, copies only declared assets/native libraries/shaders, writes device-side runtime/shader manifests, reports toolchain readiness and optionally opens Android Studio.
- schema/gplatform-android-export-manifest.v1.schema.json: JSON Schema 2020-12 for gplatform.android-export.v1.
- schema/gplatform-android-profile.v1.schema.json: versioned Level 10/Android-profile input contract.
- ../Tests/test_android_exporter.py: host-side contract/generator tests using Python 3.10+ standard library only.

## Invocation

First compose the Android manifest from the existing Level 2 project export and a selected Android profile:

python compose_android_export_manifest.py <GPlatformExportManifest.json> <android-profile.json> --asset-root <workspace/assets> --output <workspace/android-export.json>

The export workspace must contain assets/, native/ and shaders/ beneath the Android manifest directory. assets/ is the extracted project root and must contain Project.gproj, Scenes/*.gscene and Timelines/*.gtimeline. The Android profile points to nativeArtifactsRoot=native and shaderArtifactsRoot=shaders. The generated runtime manifest gives each asset, project document, shader and native library its packagedPath.

Then generate the standalone Gradle project:

python gplatform_android_exporter.py <workspace/android-export.json> --output <generated-project>

Open an existing generated project without regenerating or modifying it:

python gplatform_android_exporter.py --open-existing <generated-project>

Open Android Studio only after explicit user action:

python gplatform_android_exporter.py <manifest.json> --output <generated-project> --open-android-studio

ANDROID_STUDIO may point to the executable or installation directory. Otherwise the launcher checks studio on PATH and conventional OS install locations. It starts the IDE with an argument vector and shell=False. The generator never launches an IDE unless --open-android-studio or the non-destructive --open-existing action is explicitly supplied. Missing Android Studio does not block Gradle CLI use.

## Manifest invariants

- roots.* are relative to the manifest directory; every artifact path is relative to its declared root.
- Symlink resolution must remain within the declared root.
- nativeLibraries ABI keys must exactly equal android.abis; every ABI must contain at least one native library.
- Each native library declares a stable artifactId (identical across ABIs), its ABI-specific .so name/path, role and ownerLevel: runtime/6, renderer/5, audio/7, platform/2. Level 5 rendererArtifactIds, Level 6 runtimeArtifactIds and Level 7 audioArtifactIds must exactly match the role-specific artifactId set for every ABI.
- Shader backend must equal the selected renderer backend.
- Every asset/native/shader/project-content artifact has a SHA-256 digest; asset and project-content records also carry byte size. Asset records preserve dependency IDs; contentDocuments include Project.gproj, all scene documents and all timeline documents.
- dependencyClosureSha256 is SHA-256 of UTF-8 bytes for newline-joined lexicographically sorted records. Each record is NUL-joined assetId, path, decimal sizeBytes, sha256, and comma-joined sorted dependency IDs.
- Integration identities are explicit for Levels 2, 5, 6, 7 and 10. No implementation detail is inferred from filenames.

## Cross-level ownership

- Level 2 ProjectExportService produces the generic project manifest and dependency closure. The Android manifest composer adds the explicit Android profile, ABI/runtime artifact map, renderer/shader metadata and cross-level identities. The generator then stages the Gradle project and reports build/toolchain status.
- Level 5 contributes renderer backend/capabilities, native renderer libraries and backend-specific shader artifacts.
- Level 6 contributes runtime API/host contract and native runtime libraries. The generated GameActivity class is application glue, not the runtime.
- Level 7 contributes native audio backend artifacts.
- Level 10 supplies integration.level10.requestId, invokes the Level 2 CLI asynchronously and presents the report. Its Open in Android Studio action invokes --open-existing only after user consent.

Level 2 does not depend upward on Levels 5/6/7/10. Their artifacts and versions enter through the versioned manifest.

## Toolchain and status

Toolchain discovery is read-only. It checks the JDK major, SDK platform/build-tools directories, exact NDK revision, CMake and Gradle versions. AGP is resolved by Gradle and remains pending until Gradle sync/build. When local Gradle exists, the generator invokes its wrapper task with the pinned version. Without local Gradle, the report says bootstrap-required; no wrapper JAR is fabricated or silently downloaded. External signing reads GPLATFORM_ANDROID_KEYSTORE, GPLATFORM_ANDROID_KEYSTORE_PASSWORD, GPLATFORM_ANDROID_KEY_ALIAS and GPLATFORM_ANDROID_KEY_PASSWORD from the build environment. The report exposes only readiness, never credential values; no secret belongs in the manifest.

status=generated means manifest validation and atomic project staging succeeded. It does not mean Gradle sync/build, APK/AAB packaging, signing, deployment, rendering, audio or gameplay succeeded. playableRuntimeReady remains false until Level 6 runtime entry composition, Level 5 rendering, Level 7 audio and Level 2 runtime asset loading are implemented and device-verified.
