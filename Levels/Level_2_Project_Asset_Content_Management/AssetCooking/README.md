# Asset Cooking

Asset Cooking is the single authoritative owner of GPlatform's project package cooking and extraction implementation.

## Contents

- `include/GPlatform/Project/AssetCooker.hpp`: public cooking/extraction API and options.
- `src/AssetCooker.cpp`: package serialization, integrity checks, validation, and extraction.
- `tools/CookerMain.cpp`: command-line entry point for `GPlatformCooker`.

## Build integration

The runtime target compiles the implementation from this module and exports its include directory. The `GPlatformCooker` executable uses the command-line entry point stored here. Build-target wiring remains in the top-level source build integration (`src/CMakeLists.txt`); it is an integration reference, not a second implementation.

## Ownership rule

No Asset Cooking implementation or command-line entry point is owned outside this directory. Related project manifest, scene serialization, timeline serialization, and platform cryptography APIs remain dependencies consumed by this module; they are not duplicated here.

## Current behavior

The implementation creates and extracts portable `.gpack` archives, validates the project manifest and startup scene/timeline, protects entries with SHA-256 integrity data, supports progress cancellation and explicit asset lists, and rejects unsafe paths.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 2 may depend on systems in Level 2 and all lower levels (Levels 1 through 1). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
