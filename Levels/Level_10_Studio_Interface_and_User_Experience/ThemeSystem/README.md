# System 93 — Theme System

This directory is the sole authoritative home for GPlatform's shared theme foundation.

## Ownership

- Theme tokens, palettes, typography and layout primitives
- Theme change sets and change dispatch
- Widget styling engine and Win32 styling adapter
- Shared theme APIs consumed by editor tools
- Tests for the shared theme foundation
- Build target: `GPlatformThemeSystem` (`GPlatform::ThemeSystem`)

Theme profile persistence, profile management, import/export, recovery and the profile-management dialog are owned exclusively by System 95 in `../ThemeProfilesRepository/`.

## Integration

Theme Designer (System 94) consumes this module as its shared foundation. Theme Profiles & Repository (System 95) consumes this module and the Theme Designer preview transaction API.

## Single source of truth

Only shared theme foundation code belongs here. Theme Designer implementation and its dedicated tests belong exclusively to `../ThemeDesigner/`. Theme profile and repository implementation belongs exclusively to `../ThemeProfilesRepository/`.
