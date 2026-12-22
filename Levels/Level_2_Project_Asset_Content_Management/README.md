# Level 2 — Project, Asset and Content Management

## Purpose and ownership

Level 2 is the sole owner of project content management and canonical asset identity. It owns project/asset records and reference values, import/dependency/cooking pipelines, media processing and resource-management workflows. It does not own live World/Scene data (Level 3) or game execution/session lifecycle (Level 6).

## Systems present in this level

| System directory | Actual responsibility | Public ownership boundary |
|---|---|---|
| `ProjectManagement/` | Project document, project identity/configuration, project root and project lifecycle | Owns project-level identity and persistence; does not own asset GUIDs or runtime scenes |
| `AssetRegistry/` | Canonical asset identity, records, namespace, metadata, fingerprints and snapshots | Sole owner of `AssetReference`, `ProjectId`, `RegistryNamespace`, `AssetType` |
| `AssetReferenceResolution/` | Resolve canonical references against registry snapshots; diagnostics and rebind plans | Consumes AssetReference; does not redefine it or own the registry |
| `AssetImportPipeline/` | Import and convert external asset formats into project content | Does not own canonical identity or cooking |
| `DependencyExtraction/` | Extract asset dependencies and build dependency closure | Does not own the registry or package output |
| `AssetCooking/` | Cook/package assets for target platforms and export | Does not own source asset identity or runtime resource state |
| `AsyncMediaProcessing/` | Asynchronous media decode/transform operations | Does not own media metadata schema or asset identity |
| `MediaMetadataExtraction/` | Extract and normalize media metadata | Does not own asset records or media processing execution |
| `ResourceManagementPipeline/` | Coordinate resource acquisition/processing lifecycle for content consumers | Does not own canonical asset identity or World/Scene state |

## Dependency contract

Level 2 consumes Level 1 foundational services. Its systems may depend on other Level 2 systems through their public contracts. Level 3 consumes asset references and resolution results; Level 6 consumes project/asset services for runtime loading. Neither consumer may redefine Level 2 asset identity.

## Cross-level boundaries

- Level 1 owns generic execution, events, memory and diagnostics.
- Level 3 owns World/Scene and may store Level 2 AssetReference values.
- Level 5 owns rendering and GPU resource execution.
- Level 6 owns game runtime/session lifecycle and consumes Level 2 project/asset services.
- Level 10 owns Studio workflows and UI, not project/asset identity.

Only the nine system directories listed above are declared as Level 2 systems in this snapshot. A future system must have a real directory/implementation and an explicit owner contract before being added here.

## Audio integration boundary

Level 2 remains the sole owner of project identity, canonical `AssetReference`, registry records, import, media metadata, dependency extraction, cooking and persistent derived assets. Level 7 consumes Level 2-resolved audio content and owns only audio runtime resources and audio-domain processing. Neither level may create a duplicate asset identity or registry. See [Level 7 cross-level integration contracts](../Level_7_Audio_Engine_and_Audio_Workstation/INTEGRATION_CONTRACTS.md).
