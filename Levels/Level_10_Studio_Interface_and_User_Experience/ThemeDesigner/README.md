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
