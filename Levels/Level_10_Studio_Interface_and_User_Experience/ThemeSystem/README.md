# System 93 — Theme System

This directory is the sole authoritative home for GPlatform's shared theme foundation.

## Ownership

- Theme tokens, palettes, typography and layout primitives
- Theme profiles and persistence
- Theme change sets and change dispatch
- Widget styling engine and Win32 styling adapter
- Shared theme APIs consumed by editor tools
- Tests for the shared theme foundation
- Build target: `GPlatformThemeSystem` (`GPlatform::ThemeSystem`)

## Integration

Theme Designer (System 94) is a separate module and links this target as its shared foundation. The Theme System does not own Theme Designer UI, its editing model, or its preview-session implementation.

## Single source of truth

Only shared theme foundation code belongs here. Theme Designer implementation and its dedicated tests belong exclusively to `../ThemeDesigner/`.
