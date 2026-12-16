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
