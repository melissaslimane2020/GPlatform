# Asset Registry — Architecture and File Map

## Authority boundary

`Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/` is the only authoritative source directory for the Asset Registry.

## Files

| Path | Responsibility |
|---|---|
| `include/GPlatform/Project/AssetRegistry.hpp` | Public asset types, metadata records, query contract, and registry API |
| `src/AssetRegistry.cpp` | File discovery, type detection, persistent GUID mapping, metadata collection, hashing, querying, duplicate lookup, and byte loading |
| `README.md` | Scope, responsibilities, persistence, and ownership rules |
| `ARCHITECTURE_FILE_MAP.md` | Module boundary and file ownership |
| `CHANGELOG.md` | Registry migration history |

## Data flow

1. A caller supplies the project root and asset directory to `AssetRegistry::Scan`.
2. The registry loads the prior project-local `.gplatform-assets` index.
3. It recursively discovers regular files and reads file size and modification time.
4. It detects known asset types by extension and reuses known GUIDs by normalized relative path; new paths receive a GUID.
5. It calculates SHA-256 and asks the shared media metadata extractor for supported image/audio/video metadata.
6. It writes a complete replacement index through a temporary file and an atomic Windows replacement.
7. The in-memory snapshot supports lookup by GUID/path, filtering/sorting, duplicate lookup, and resource-managed byte loading.

## External shared dependencies

Core GUID generation, Core resource management, and media metadata extraction remain owned by their respective shared modules. They are consumed through their public headers and are not copied or reimplemented here.

## Migration rule

No registry implementation file may be added back under ProjectManagement, the root include/source trees, or another Level. New registry-specific implementation and tests must be placed under this directory.
