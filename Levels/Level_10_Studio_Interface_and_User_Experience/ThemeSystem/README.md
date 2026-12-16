# System 93 — Theme System

This directory is the single authoritative home for GPlatform's theme and visual-style system.

## Ownership

- Public API: `include/GPlatform/Editor/`
- Theme tokens, palettes, typography and layout primitives
- Theme designer, preview sessions, change notifications and profile persistence
- Widget styling engine and Win32 styling adapter
- Tests: `tests/`
- Build target: `GPlatformThemeSystem` (`GPlatform::ThemeSystem`)

## Integration

The `GPlatformThemeSystem` target is built by this module. Editor UI consumes its public API and links the target; it does not own or compile a second copy of theme implementation files.

## Single source of truth

No theme, palette, typography, profile, preview, or widget-styling implementation may be added elsewhere in the repository. All future changes and tests for this system belong here.
