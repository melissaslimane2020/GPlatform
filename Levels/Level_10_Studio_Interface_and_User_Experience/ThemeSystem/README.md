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

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 10 may depend on systems in Level 10 and all lower levels (Levels 1 through 9). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
