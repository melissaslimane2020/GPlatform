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
