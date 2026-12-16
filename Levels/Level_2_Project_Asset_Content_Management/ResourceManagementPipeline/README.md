# GPlatform Resource Management Pipeline

This directory is the canonical ownership boundary for runtime resource residency and renderer-resource lifetime coordination.

## Current repository status

At the 2026-12-16 review, this directory contains architecture/documentation files only. The runtime implementation files described below are planned/expected entry points and are **not currently present in this directory**. Do not treat the design description as proof of an integrated runtime implementation.

## Intended public entry point

- Planned header: `include/GPlatform/Renderer/RuntimeAssetResolver.hpp`
- Planned implementation: `src/RuntimeAssetResolver.cpp`
- Intended namespace: `GPlatform::Renderer`
- Intended main type: `RuntimeAssetResolver`

The detailed implementation requirements, missing-file inventory, architecture boundaries, testing strategy, and phased roadmap are documented in [RESOURCE_MANAGEMENT_PIPELINE_ARCHITECTURE_AND_ROADMAP.md](RESOURCE_MANAGEMENT_PIPELINE_ARCHITECTURE_AND_ROADMAP.md).

## Responsibilities

- Discover model/material/texture and other supported resource references from runtime consumers.
- Resolve stable asset IDs through the authoritative project asset services.
- Coordinate asynchronous loading and reuse resident resources.
- Track ownership, dependencies, revisions, and resource generations.
- Coordinate renderer/GPU upload and safe release through renderer-owned APIs.
- Enforce CPU/GPU memory budgets and safe eviction.
- Invalidate stale residency on project changes, asset revisions, and graphics-device resets.
- Expose diagnostics and measurable lifecycle state.

## Ownership boundaries

- `AssetRegistry` owns authoritative project asset identity and indexing.
- `AssetImportPipeline` owns source-format decoding and conversion.
- `AssetReferenceResolution` owns durable reference repair and validation.
- `AssetCooking` owns offline target packaging/cooking.
- `AsyncMediaProcessing` owns its media-analysis jobs and generated artifacts.
- `ResourceManagementPipeline` owns runtime residency coordination and renderer-resource lifetime orchestration; it must not duplicate upstream services or renderer internals.

No competing authoritative runtime resolver or cache-lifetime coordinator may be introduced outside this directory.

## Architecture constraints

- Level 2 may depend on Level 2 and lower levels only; no higher-level dependency.
- Same-level dependencies must use documented public contracts and remain acyclic.
- All authoritative implementation and tests for this system belong under this module.
- Never claim a capability is implemented or verified without source, integration, and test evidence.
