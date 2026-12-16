# Project Management System

## نظام إدارة المشاريع

This directory is the single authoritative home for GPlatform's project-management implementation.

It owns:
- Project creation, opening, closing, identity, manifest, settings and persistence.
- Project documents, recovery and autosave.
- Project creation, documents, recovery and persistence. Media Library is owned exclusively by the sibling `MediaLibrary` module; durable asset-reference resolution is owned by the dedicated `AssetReferenceResolution` module.
- The project's foundational Timeline engine, serialization, playback and composition.
- The corresponding project and Timeline tests.

The Asset Registry and Asset Import Pipeline are independent Level 2 systems with their own authoritative directories. This module consumes their public APIs where required.

The Scene runtime and general-purpose audio subsystems remain separate engine systems; this module consumes their public APIs where required. Distributable project packaging, cooking, and export are owned exclusively by `Levels/Level_6_Game_Runtime_and_Execution/GamePackagingAndCooker/`.

Build orchestration remains registered by the repository's top-level CMake files, while implementation and module tests live here.
