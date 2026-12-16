# System 94 — Theme Designer

This directory is the single authoritative home for GPlatform's Theme Designer.

## Ownership

- Native Theme Designer workspace and editing UI
- Transactional editing model, token and widget-style editing
- Undo/redo, validation, comparison, save, export and preset operations
- Isolated live preview sessions with commit/cancel behavior
- Dedicated designer and preview tests
- Build target: `GPlatformThemeDesigner` (`GPlatform::ThemeDesigner`)

## Integration

The module depends on System 93's `GPlatformThemeSystem` for shared theme tokens, theme management, styling primitives and change dispatch. The shared foundation does not contain a second copy of this designer implementation.

## Single source of truth

All Theme Designer implementation, public headers, preview-session implementation, tests and module build configuration belong only in this directory.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 10 may depend on systems in Level 10 and all lower levels (Levels 1 through 9). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
