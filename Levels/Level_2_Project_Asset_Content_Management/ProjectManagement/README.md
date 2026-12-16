# Project Management System

## نظام إدارة المشاريع

This directory is the single authoritative home for GPlatform's project-management implementation.

It owns:
- Project creation, opening, closing, identity, manifest, settings and persistence.
- Project documents, recovery and autosave.
- Project creation, documents, recovery and persistence. Media Library is owned exclusively by the sibling `MediaLibrary` module; durable asset-reference resolution is owned by the dedicated `AssetReferenceResolution` module.
- The corresponding project tests.

The Asset Registry and Asset Import Pipeline are independent Level 2 systems with their own authoritative directories. This module consumes their public APIs where required.

The Scene runtime and general-purpose audio subsystems remain separate engine systems; this module consumes their public APIs where required. Distributable project packaging, cooking, and export are owned exclusively by `Levels/Level_6_Game_Runtime_and_Execution/GamePackagingAndCooker/`.

The independent video-editing Timeline Engine is owned exclusively by `Levels/Level_8_Video_Editing_Studio/TimelineEngine/`. This module owns only project management and its project-specific tests.

Build orchestration remains registered by the repository's top-level CMake files.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 2 may depend on systems in Level 2 and all lower levels (Levels 1 through 1). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
