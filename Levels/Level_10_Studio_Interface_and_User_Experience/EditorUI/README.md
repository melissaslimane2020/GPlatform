# System 86 — Editor UI

This directory is the sole authoritative home for the GPlatform editor user-interface system.

## Ownership

- Public API: `include/GPlatform/Editor/`
- Implementation: `src/`
- System tests: `tests/`
- Build integration: this module's `CMakeLists.txt`

The module owns editor panels and workspace windows, Creator Studio windows, theme design and preview sessions, theme profiles and repositories, widget styling, and the Win32 styling adapter.

## Integration

The `GPlatformEditorUI` target is built by the main application through this module. The application entry point and platform host remain outside this module and consume its public API.

## Single-source-of-truth rule

Do not add parallel Editor UI implementations elsewhere in the repository. New Editor UI APIs, implementations, and tests belonging to Editor UI belong here. External systems may include this module's public headers and link its target, but must not duplicate its implementation.
