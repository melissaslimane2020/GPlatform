# Windows Editor Host (Level 10)

This module contains the Windows editor host implementation: window classes,
menus, message dispatch, editor command routing, and platform-specific UI
integration. The owning module's `CMakeLists.txt` builds the `GPlatform`
executable and its process entry-point library.

The process entry point is `src/WinMain.cpp`. Its responsibilities are COM
apartment setup/teardown and invoking
`GPlatform::Editor::RunWindowsEditorHost`. The entry point is compiled into
the `GPlatformWindowsEditorHostEntryPoint` target so its startup contract can
be tested independently while remaining linked into the production executable.

Application-wide service composition and lifecycle are coordinated by the
Level 10 `ApplicationComposition` module. The host registers concrete stage
callbacks against public interfaces supplied by the owning levels; it does not
duplicate Level 2 project/asset, Level 3 scene, Level 5 rendering, or Level 6
runtime implementations.

The startup dependency order and reverse shutdown contract are documented in
`../ApplicationComposition/README.md`.

## Tests

The `tests/Integration` suite links the owning entry-point target and verifies
that the process entry point initializes an STA COM apartment before invoking
the host, forwards the instance/show-command arguments and return value, and
balances COM initialization before returning to the caller. The Windows UI
message loop and command handlers remain separate host-level integration
coverage and are not claimed as tested by this entry-point suite.
