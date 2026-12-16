# System 92 — World Editor Window

This directory is the sole authoritative home of the GPlatform World Editor Window.

## Ownership

- Public API: `include/GPlatform/Editor/WorldEditorWindow.hpp`
- Win32 window implementation: `src/WorldEditorWindow.cpp`
- Build target: `GPlatformWorldEditorWindow`
- Build definition: this module's `CMakeLists.txt`

## Responsibilities

The independent World Editor workspace provides isolated multi-world editing, world lifecycle controls, entity creation/deletion/renaming, transform editing, hierarchy parenting, subtree enable/disable, active-scene import, apply-back to the editor scene, snapshot save/load, and world validation.

## Dependencies

The module consumes the existing SceneManager, ECS World, World Persistence, and World Hierarchy systems. Those systems remain independently authoritative in their own modules; this module does not copy or replace them.

## Integration

The application host opens the window through the public API. The application entry point remains outside this module and links `GPlatformWorldEditorWindow`.

## Single-source-of-truth rule

No World Editor Window implementation, public API, or private implementation copy may live outside this directory. Other modules may call the public API and link the target, but must not own or duplicate the window implementation.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 10 may depend on systems in Level 10 and all lower levels (Levels 1 through 9). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
