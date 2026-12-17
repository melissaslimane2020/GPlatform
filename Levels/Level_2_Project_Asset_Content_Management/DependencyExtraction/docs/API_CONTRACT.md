# Dependency Extraction API Contract

## Preferred request

Use `DependencyAnalysisService::Analyze` with:

- Canonical project root.
- A stable vector copied from one AssetRegistry snapshot.
- Explicit `rootAssetIds`.
- `DependencyAnalysisOptions`.
- A `std::stop_token` for cancellation.

The result schema is version 1. Status is one of `Succeeded`, `Failed`, or `Cancelled`. Failure diagnostics include a stable enum code, asset ID where known, owner path, source token, resolved path, and human-readable message.

## Result invariants

- A successful result contains only assets reachable from the explicit roots.
- The graph is an ordered map of ordered target sets.
- Reachable IDs and provenance edges are sorted before return.
- Every edge records the owner path and original source reference.
- Duplicate references may produce multiple provenance edges while the graph projection deduplicates target IDs.
- Failed/cancelled results contain no graph, edges, or reachable IDs.
- Unsupported formats are errors, not empty-success results.

## Compatibility API

`DependencyExtractionService::Resolve` remains available for existing callers. It reads roots from legacy graph keys beginning with `scene:` or `timeline:`, delegates to the new request/result path, and commits merged edges only after success. An empty legacy root set remains a successful no-op for compatibility.

New consumers must not encode root semantics in graph-key prefixes. Pass explicit asset IDs to `Analyze`.

## Diagnostic codes

`InvalidProjectRoot`, `InvalidAssetId`, `DuplicateAssetId`, `InvalidAssetPath`, `DuplicateAssetPath`, `MissingRootAsset`, `MissingDependency`, `UnsafeReference`, `UnsupportedFormat`, `ExtractorFailure`, `CycleDetected`, `ResourceLimitExceeded`, and `Cancelled`.

## Compatibility policy

The old boolean/string API is a compatibility adapter, not the preferred contract. The result schema version must be incremented when serialized result semantics change. No binary ABI stability guarantee is currently made.
