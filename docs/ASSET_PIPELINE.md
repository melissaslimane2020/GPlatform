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

## Media library service (initial backend)

`MediaLibraryService` is part of `GPlatformRuntime` and operates on the existing AssetRegistry rather than maintaining a second index. It exposes single-file import, rename, move, copy, trash, and restore operations. Destinations are constrained to the configured asset directory, copy operations use no-overwrite semantics, and rename/move attempt rollback if registry refresh fails. Trash entries store their original relative path in `.gplatform-trash`; the registry retains missing-path GUID tombstones so restoring to the original location can reuse its prior identity. Registry index replacement is written to a unique temporary file and committed with `MoveFileExW(MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)`.

Asset classification now recognizes common video extensions (MP4, MOV, MKV, AVI, WMV, WebM, M4V), additional audio extensions (AAC, M4A, WMA, AIFF), and WebP images. Classification is extension-based; it is not proof that a file's content is valid or decodable.

The `GPlatform.MediaLibrary` test target covers the current file-operation API, collision handling, rename/move/copy/trash/restore, and GUID reuse after restoring a trashed asset. The test has been added to CMake but has not been executed in this change environment.

Not yet implemented in this phase: Media Foundation/WIC media-detail extraction (duration, codecs, dimensions, frame rate, audio format), persistent structured media metadata, asynchronous/batch operations and cancellation, SHA-256 duplicate detection, previews/thumbnails/waveforms, full Content Browser management UI and multi-select/search/sort, and editor/mixer handoff APIs. The existing Content Browser remains the simple asset list described above.
