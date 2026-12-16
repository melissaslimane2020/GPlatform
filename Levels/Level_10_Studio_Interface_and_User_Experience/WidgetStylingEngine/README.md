# System 96 — Widget Styling Engine

This directory is the sole authoritative home for GPlatform's widget styling engine and its native Win32 presentation adapter.

## Ownership

- Per-widget base style definitions and validated style patches
- Normal, hover, pressed, focus, selected, disabled, checked, expanded, collapsed, error, warning and loading states
- Style resolution and widget-keyed state storage
- Win32 HWND tree attachment and logical widget-key resolution
- Native Win32 color-message handling, owner-draw buttons/menus/list/combo controls and custom-draw integration
- GDI font/brush resource ownership and lifecycle
- Unit and Win32 adapter integration tests
- Build target: `GPlatformWidgetStylingEngine` (`GPlatform::WidgetStylingEngine`)

## Integration contract

The shared theme foundation in `../ThemeSystem/` owns theme palettes and metrics. This module consumes those value types and provides the engine and Win32 adapter. ThemeSystem links this module and exposes the styling engine through its ThemeManager integration; it does not contain a second copy of the engine or adapter.

## Single source of truth

All implementation, public styling headers, Win32 adapter code and dedicated tests for System 96 live only in this directory. No implementation files for this system remain in ThemeSystem or another project directory.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 10 may depend on systems in Level 10 and all lower levels (Levels 1 through 9). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
