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
