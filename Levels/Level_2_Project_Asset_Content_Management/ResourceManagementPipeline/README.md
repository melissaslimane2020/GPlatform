# GPlatform Resource Management Pipeline

This directory is the single authoritative home for runtime resource resolution and residency synchronization.

## Public entry point

- Header: `include/GPlatform/Renderer/RuntimeAssetResolver.hpp`
- Implementation: `src/RuntimeAssetResolver.cpp`
- Namespace: `GPlatform::Renderer`
- Main type: `RuntimeAssetResolver`

## Responsibilities

- Discover model, material, and texture GUIDs referenced by enabled scene entities.
- Resolve those GUIDs through the active `GameRuntime` project asset services.
- Load each referenced resource once per active project revision and retain it in the runtime renderer.
- Avoid repeated loads for already-resident resources.
- Remove renderer resources when their last scene reference disappears.
- Invalidate all tracked residency when the project root or asset revision changes.
- Track failed GUIDs to avoid retrying the same failed load every frame.
- Reset renderer residency and resolver state explicitly.

## Runtime flow

1. The scene supplies stable model/material/texture asset GUID references.
2. `RuntimeAssetResolver::Synchronize` builds the set of currently referenced GUIDs.
3. Already-loaded GUIDs are reused; newly referenced GUIDs are loaded through `GameRuntime`.
4. Loaded data is transferred to the renderer's model/material/texture stores.
5. Unreferenced resources are removed from the renderer and the resolver's residency sets.
6. A project-root or asset-revision change invalidates the previous residency snapshot.

## Ownership boundaries

- `AssetRegistry` remains the authoritative project asset identity/index service.
- `AssetImportPipeline` remains the authoritative source-format decoding and conversion service.
- This module owns runtime residency synchronization and renderer cache lifetime; it must not duplicate registry indexing or format importers.
- Renderer storage remains owned by the renderer. The resolver coordinates residency and releases entries through the renderer API.

No competing runtime resource resolver or cache-lifetime coordinator may be added outside this directory. Other modules must consume this public API.
