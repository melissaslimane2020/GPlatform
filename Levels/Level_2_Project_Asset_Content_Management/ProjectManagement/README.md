# Project Management System

## نظام إدارة المشاريع

This directory is the single authoritative home for GPlatform's project-management implementation.

It owns:
- Project creation, opening, closing, identity, manifest, settings and persistence.
- Project documents, recovery and autosave.
- Project creation, documents, recovery, packaging and export. Media Library is owned exclusively by the sibling `MediaLibrary` module; durable asset-reference resolution is owned by the dedicated `AssetReferenceResolution` module.
- Project packaging and export. Dependency extraction is owned exclusively by the sibling DependencyExtraction module.
- The project's foundational Timeline engine, serialization, playback and composition.
- The corresponding project and Timeline tests.

The Asset Registry and Asset Import Pipeline are independent Level 2 systems with their own authoritative directories. This module consumes their public APIs where required.

The Scene runtime and general-purpose audio subsystems remain separate engine systems; this module consumes their public APIs where required.

Build orchestration remains registered by the repository's top-level CMake files, while implementation and module tests live here.
