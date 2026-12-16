# Project Export — Architecture File Map

| Path | Responsibility |
|---|---|
| `include/GPlatform/Project/ProjectExportService.hpp` | Public export job API, states, dependency and snapshot data, options, cancellation and package verification. |
| `src/ProjectExportService.cpp` | Validation, dependency graph resolution, SHA-256, package cooking, manifest/report output and integrity verification. |
| `CMakeLists.txt` | Registers the implementation and public include directory with `GPlatformRuntime`. |
| `README.md` | Module ownership and runtime contract. |

## Dependency direction

Project Export consumes public interfaces from Project Management, Asset Registry, Asset Cooking, Dependency Extraction, Scene serialization and Timeline serialization. Those systems retain their own ownership. Project Export is the only owner of the project-distribution workflow.

## Build integration

The runtime's `src/CMakeLists.txt` adds this directory after defining `GPlatformRuntime` and its sibling Level 2 dependencies. This module contributes its source and public include directory to that runtime target; it does not create a duplicate runtime or a second export implementation.
