# Asset Pipeline

## Discovery and identity

AssetRegistry recursively scans the project's configured asset directory. Every file receives a persistent GUID in the project-root .gplatform-assets index. Existing path/GUID-only indexes remain readable. New index records also persist the detected type, byte size, and last-write timestamp. Metadata is refreshed from the filesystem during scans.

Detected categories:
- Model: OBJ, FBX, glTF, GLB (only OBJ is currently decoded).
- Material: MTL.
- Texture: BMP, PNG, JPEG, TIFF, GIF, ICO (decoded through Windows Imaging Component).
- Audio: WAV, MP3, OGG, FLAC (discovery only).
- Shader: HLSL, HLSLI, FX (discovery only).
- Unknown: all other file types.

## Import and runtime resources

AssetPipeline resolves GUIDs through the registry and loads typed resources through ResourceManager:
- OBJ imports positions, normals, UV coordinates, polygon faces, negative indices, and material groups. Polygon faces are triangulated using a triangle fan; missing normals are generated per face.
- MTL imports named material libraries, diffuse color (Kd), opacity (d/Tr), and diffuse texture references (map_Kd).
- Raster images are decoded by WIC into bounded RGBA8 CPU buffers. Images larger than 16384 pixels on either axis or 512 MiB decoded size are rejected.
- Meshes, complete MTL libraries, and textures are cached by normalized source path and resource type. Raw bytes and typed imported representations can coexist; repeated typed loads reuse cached resources.

## Renderer bridge and current limits

The editor selects the first OBJ asset that imports successfully when a project is opened or rescanned. The D3D11 viewport uploads its positions/normals-derived preview colors and 32-bit indices into GPU buffers. This confirms the OBJ import output can reach the renderer's GPU resource path.

This is a preview bridge, not a completed model workflow: all enabled entities currently use the same preview mesh; there is no per-entity Model component/asset assignment UI, no material/texture shader binding or GPU texture upload, and FBX/glTF/audio/shader importers are not implemented. map_Kd is recorded and its texture is loaded into the resource cache when it resolves to a registered project asset.

## Tests

With GPLATFORM_BUILD_TESTS=ON, GPlatform.CoreSystems exercises asset classification and metadata, persistent GUIDs across rescans, OBJ quad triangulation, MTL parsing and diffuse texture dependency resolution, WIC BMP decoding, and typed resource cache reuse.


## Scene model assignment and renderer resources

- Entities may own a `ModelComponent` containing the persistent asset GUID from the asset registry.
- Scene format version 2 writes a `MODEL` record for each assigned entity. The loader continues to accept version 1 scenes, which have no model records.
- The Content Browser lists scanned assets in the left workspace panel. Select an entity in Hierarchy and double-click a Model row to assign it; use File → Import Asset to copy a file into the project asset directory and refresh the registry.
- The D3D11 viewport resolves each entity's model GUID independently. Vertex/index buffers are cached by GUID and released on project changes.
- OBJ material ranges are drawn separately. Diffuse colors and opacity are supplied to the material shader; WIC-decoded diffuse textures are uploaded to D3D11 shader-resource views and cached by normalized source path.

Current boundaries:
- OBJ is the only model format decoded by the current importer; FBX and glTF/GLB are classified but not decoded.
- Material support covers the OBJ/MTL diffuse color, opacity, and `map_Kd` path. Advanced PBR maps, normal maps, alpha blending, and material editing UI are not implemented.
- Content Browser import supports selecting multiple files in one operation and importing a complete folder tree. Files are copied into the project asset directory, folder-relative paths are preserved for folder imports, and filename collisions receive a non-overwriting numbered suffix. Per-file failures are reported without aborting the remaining batch. The current Win32 import path is synchronous; it does not yet provide background queues, progress/cancellation, drag-and-drop, thumbnail generation, metadata-rich media details, or a dedicated media-management workspace.
- Creator Studio now reports a recording to the editor only after the recorder has finalized and validated the MP4. When a project is open, the editor registers the recording in the project asset registry; recordings outside the project Assets directory are copied into it without overwriting an existing file. If no project is open, the validated recording remains at its chosen output path and is not silently moved.
- Unassigned entities still use the built-in cube fallback.

## Asset library query API

`AssetRegistry::QueryAssets` provides a real in-memory query over the current registry snapshot. It supports case-insensitive path/name substring search, an optional asset-type filter, and deterministic ascending/descending sorting by filename, type, byte size, last-write timestamp, or known media duration. A zero/unknown duration remains an ordinary zero value; the query does not infer missing metadata. Results are value snapshots, so callers do not retain pointers into the registry after a rescan.

This is a backend capability only: the current Content Browser controls have not yet been wired to this query API, and multi-selection/batch operations remain outstanding.

## Media library service (initial backend)

`MediaLibraryService` is part of `GPlatformRuntime` and operates on the existing AssetRegistry rather than maintaining a second index. It exposes single-file import, rename, move, copy, trash, and restore operations. Destinations are constrained to the configured asset directory, copy operations use no-overwrite semantics, and rename/move attempt rollback if registry refresh fails. Trash entries store their original relative path in `.gplatform-trash`; the registry retains missing-path GUID tombstones so restoring to the original location can reuse its prior identity. Registry index replacement is written to a unique temporary file and committed with `MoveFileExW(MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)`.

Asset classification now recognizes common video extensions (MP4, MOV, MKV, AVI, WMV, WebM, M4V), additional audio extensions (AAC, M4A, WMA, AIFF), and WebP images. Classification is extension-based; it is not proof that a file's content is valid or decodable.

The `GPlatform.MediaLibrary` test target covers the current file-operation API, collision handling, rename/move/copy/trash/restore, and GUID reuse after restoring a trashed asset. The test has been added to CMake but has not been executed in this change environment.

## Media metadata and Content Browser operations

The asset index now writes the version marker `# GPLATFORM_ASSET_INDEX 2`. The reader accepts the previous unversioned quoted path/GUID/type/size/timestamp records and preserves their GUIDs while rewriting them into v2. V2 appends decoder-reported metadata to each record and continues to use a temporary file plus write-through replacement. Existing v1 fields remain in their original order.

- Windows Imaging Component (WIC) reads the first image frame dimensions, decoder-exposed metadata query values (including EXIF-family tags where available), and an embedded ICC profile (up to 4 MiB) for decodable raster images.
- Media Foundation reads presentation duration and enumerates the source presentation descriptor's stream list. Each stream records its major type, codec subtype, video dimensions/frame rate, and audio sample rate/channel count/bit depth where exposed. The legacy summary fields still reflect the first video and first audio stream.
- Missing or unsupported values remain zero/empty; the index does not substitute guessed values. Metadata is reused while file size and last-write timestamp remain unchanged.
- Content Browser now displays byte size, media duration and image/video dimensions when available. Import, rename, copy, move, trash and restore-last-trashed controls call `MediaLibraryService` and surface operation failures. The service exposes `ListTrash`, which reconstructs trash entries from the on-disk `.origin` manifests and validates that restore destinations remain inside the configured asset directory. This listing survives service/editor reconstruction and is covered by a restart-style service test. The current Content Browser still exposes only restore-last-trashed; a dedicated persistent trash browser UI and multi-entry restore controls remain unimplemented.

Known limits: WIC metadata is limited to query paths exposed by the installed decoder; orientation and pixel-format normalization are not yet applied to the preview pipeline. Media Foundation enumerates streams exposed through the presentation descriptor but does not yet provide a comprehensive, container-specific tag reader for every format. Metadata extraction and full-file hashing are synchronous during registry scans. The Content Browser still lacks a search box, sorting/filter controls, multi-selection batch actions, progress/cancellation, thumbnails/previews/waveforms, and a persistent trash/restore browser. Editor/Video Editor/Audio Mixer handoff APIs are not part of this increment.

The migration regression test verifies that an old index preserves its existing GUID and is rewritten with the v2 header. Windows compilation, CTest, decoder integration tests against real media fixtures, and interactive UI validation have not been run in this environment.


## Content Browser media library controls

The Windows Content Browser now reads its visible asset rows from `AssetRegistry::QueryAssets`. The search edit applies case-insensitive path/name matching; the type selector filters the supported asset categories; the sort selector applies the query API's five sort keys in ascending or descending order. The list view supports multi-selection. Copy, move, and trash iterate the selected asset GUIDs and report the number completed plus the first failure; rename intentionally remains a single-selection operation because one destination filename cannot safely describe several source assets.

The `View Trash` control switches the same list into a persistent trash view populated from `MediaLibraryService::ListTrash`, not from session-only state. Selecting one or more entries and pressing `Restore` invokes the service for each selected GUID. Asset-only controls are disabled while viewing trash. This UI integration is implemented in the Win32 editor source; Windows compilation and interactive verification have not yet been performed.

The remaining media requirements are not claimed complete: EXIF/ICC and complete stream/container enumeration, actual image/video/audio preview and generated thumbnails/waveforms, asynchronous cancellable processing queues, SHA-256 duplicate detection, and explicit asset handoff APIs for Video Editor and Audio Mixer still require implementation and tests.


## Content hashing and duplicate detection

Asset index version 3 persists a lowercase hexadecimal SHA-256 digest per discovered file. The registry computes the digest with Windows CNG (`BCrypt`) using a bounded 1 MiB streaming buffer; it does not load entire media files into memory. Each successful registry scan recomputes the digest from the current file contents; file size and timestamp are not treated as proof that bytes are unchanged. `AssetRegistry::FindDuplicatesBySha256(assetId)` returns other current registry records with the exact same 256-bit digest; matching filenames or sizes alone are never treated as duplicates. Version 2 and legacy records remain readable and are upgraded during the next successful scan. Hashing and decoder metadata extraction currently occur synchronously during `AssetRegistry::Scan`; it is not yet moved to a cancellable background queue, and a file whose size and timestamp are both externally preserved after content mutation requires a forced rehash to detect that mutation.

The media library regression test asserts the known SHA-256 of its fixture and verifies that a second imported copy is found by content digest. This source test has been added but not executed in this environment.


## Decoder metadata and native media streams (index v4)

The v4 asset index persists SHA-256 together with decoder metadata tags and per-stream records while continuing to read the older unversioned, v2, and v3 records. For raster images, WIC enumerates metadata query paths exposed by the decoder (including EXIF-family fields where present) and stores the ICC profile bytes when the decoder exposes a profile within the configured 4 MiB bound. For audio/video, Media Foundation reads the presentation duration and enumerates the stream descriptors reported by the source, recording each stream's major type, subtype/codec identifier, video dimensions/frame rate, and audio sample rate/channel count/bit depth when available. The legacy summary fields remain populated from the first video and first audio streams for existing consumers.

This is decoder-exposed metadata, not a guarantee that every proprietary container tag or every metadata namespace is supported by Windows codecs. A source whose presentation descriptor cannot be created will not receive the per-stream enumeration; unsupported values remain absent. Metadata extraction and hashing still run synchronously as part of a registry scan. Background scheduling, cancellation, container-specific metadata fallbacks, real-media fixture coverage, and runtime validation remain outstanding.


## Asynchronous shared media processing service

MediaProcessingService is a project-scoped worker queue. It owns a bounded worker set (1-8 workers), stable job IDs, queued/running/completed/failed/cancelled states, monotonic progress snapshots, cooperative cancellation during streaming SHA-256 and WAV sample processing, and a shutdown path that cancels outstanding work and joins workers. Each job uses the existing asset GUID and resolves its source under the configured project asset directory; generated artifacts are stored under .gplatform-media-cache/<asset-guid>/.

The service currently performs streaming SHA-256, the existing WIC/Media Foundation metadata extraction, WIC PNG thumbnail generation for raster images (maximum 512 pixels per axis), and waveform peak extraction from PCM/IEEE-float RIFF WAV files. The waveform is generated from decoded sample values and written as a versioned binary artifact. Results can be retrieved as a shared MediaAssetReference containing the original GUID, source path, metadata, and artifact paths, allowing editor subsystems to consume the same identity and outputs.

Important current boundaries: registry scans still perform their existing synchronous metadata/hash work; this new queue is not yet wired into the Content Browser or used to replace the scan path. Waveform generation currently supports PCM/IEEE-float RIFF WAV only. Video-frame thumbnail extraction, persistent registry-result reconciliation, editor UI progress/cancel controls, and actual Video Editor/Audio Mixer consumer call sites remain outstanding. The new service test is source coverage only until a Windows build and CTest run are performed.


## Asset reference resolution and recovery

`AssetReferenceResolver` resolves durable asset references in this order: persistent GUID, last-known project-relative path, then an exact SHA-256 content match constrained by the expected asset type. A successful stale-reference recovery returns the current registry record and can explicitly rebind the caller's GUID, path, and digest. Batch validation reports a result for every reference without mutating caller data.

Recovery is conservative by design. A content match is accepted only when exactly one current indexed asset has the requested digest and expected type; duplicate matches are reported as ambiguous and are never auto-bound. A declared digest mismatch is not silently ignored. Absolute paths, traversal paths, and paths that resolve outside the configured asset directory (including through filesystem links) are rejected. Legacy references without a digest can still resolve by their existing GUID or exact last-known path, but cannot use content-based recovery.

The API is available from `GPlatform::Project::AssetReferenceResolver`. It operates on the current `AssetRegistry` snapshot; callers must refresh the registry after filesystem changes before resolving. Rebinding updates the in-memory reference supplied by the caller; persistence into a scene/document remains the responsibility of that owning serializer and must be committed only after its own validation succeeds.

`GPlatform.AssetReferenceResolution` covers direct GUID resolution, moved-file recovery by verified SHA-256, explicit rebinding, duplicate-content ambiguity, expected-type filtering, unsafe path rejection, and non-mutating batch validation. Source tests are registered in CMake; execution and Windows runtime behavior are not claimed until run on the supported MSVC toolchain.

## GPlatform level architecture and canonical placement

- **Canonical system location:** `Levels/` is the sole official home for every system, subsystem, feature module, or future addition that belongs to one of GPlatform's defined level domains. Place it under its owning `Levels/Level_N_.../` directory and module; never create a parallel authoritative implementation elsewhere.
- **Narrow exception:** content may remain outside `Levels/` only when it is genuinely repository-wide infrastructure or project governance/documentation that does not belong to any system/domain represented by the Levels hierarchy. Convenience, historical location, or cross-level consumption alone is not an exception.
- **Dependency direction:** systems may consume same-level systems through explicit acyclic public contracts and all lower-level systems through their published contracts. They must not depend on higher levels.
- **Upward impact:** lower-level contract changes can directly affect higher-level consumers. Record affected consumers, compatibility expectations, migration notes, and verification evidence.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
