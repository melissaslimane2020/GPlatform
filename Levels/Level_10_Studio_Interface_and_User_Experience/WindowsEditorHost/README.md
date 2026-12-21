# Windows Editor Host (Level 10)

This module contains the Windows editor host implementation: window classes,
menus, message dispatch, editor command routing, and platform-specific UI
integration. It is compiled into the `GPlatform` executable by `src/CMakeLists.txt`.

The process entry point remains `src/Platform/Windows/WinMain.cpp`. Its only
responsibilities are COM apartment setup/teardown and invoking
`GPlatform::Editor::RunWindowsEditorHost`.

Application-wide service composition and lifecycle are coordinated by the
Level 10 `ApplicationComposition` module. The host registers concrete stage
callbacks against public interfaces supplied by the owning levels; it does not
duplicate Level 2 project/asset, Level 3 scene, Level 5 rendering, or Level 6
runtime implementations.

The startup dependency order and reverse shutdown contract are documented in
`../ApplicationComposition/README.md`.
