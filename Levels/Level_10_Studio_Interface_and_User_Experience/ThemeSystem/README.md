# System 93 — Theme System

This directory is the sole authoritative home for GPlatform's shared theme foundation.

## Ownership

- Theme palette, typography and shared layout metrics
- Theme change sets and change dispatch
- Shared theme token registry and theme manager integration
- Theme foundation APIs consumed by editor tools
- Theme foundation tests
- Build target: `GPlatformThemeSystem` (`GPlatform::ThemeSystem`)

Widget styling data types, style-state resolution, the styling engine, native Win32 adapter and their dedicated tests are owned exclusively by System 96 in `../WidgetStylingEngine/`. This module consumes System 96 through its public target and ThemeManager integration; it does not own or duplicate those implementation files.

Theme Designer (System 94) consumes this module as its shared foundation. Theme Profiles & Repository (System 95) consumes this module and the Theme Designer preview transaction API.

## Single source of truth

Only shared theme foundation code belongs here. Theme Designer implementation and its dedicated tests belong exclusively to `../ThemeDesigner/`. Theme profile and repository implementation belongs exclusively to `../ThemeProfilesRepository/`. Widget styling implementation belongs exclusively to `../WidgetStylingEngine/`.
