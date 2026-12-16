# System 95 — Theme Profiles & Repository

This directory is the sole authoritative home for theme profile persistence and repository management.

## Ownership

- Profile snapshot capture, validation and restoration
- Persistent profile metadata, manifest and active-profile state
- Create, rename, duplicate, delete and activate profiles
- Import and export of theme profile files
- Repository integrity checks and recovery
- Profile-management dialog
- Dedicated repository and persistence tests
- Build target: `GPlatformThemeProfilesRepository` (`GPlatform::ThemeProfilesRepository`)

## Storage contract

The repository stores user data under the application data directory. Each profile has its own stable ID and payload under `Profiles/<profile-id>/`; the repository manifest, active-theme pointer and independently recoverable profile metadata remain part of the repository's persistence contract.

## Integration

System 95 consumes the shared theme foundation from System 93 and the preview transaction API from System 94. The application and editor UI consume System 95 through its public headers and CMake target.

## Single source of truth

All profile and repository implementation, headers, dialog code and tests belong here. No profile persistence implementation is owned by ThemeSystem or another module.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 10 may depend on systems in Level 10 and all lower levels (Levels 1 through 9). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
