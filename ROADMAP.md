# GPlatform Roadmap

A phase is complete only after its functionality is integrated and its applicable checks have been executed.

| Phase | Scope | Status |
|---|---|---|
| 1 | Windows application foundation, build system, core logging | Implemented in source; Windows build verification pending |
| 2 | Project Manager, Project Manifest, asset GUID registry, Scene Management, ECS, Hierarchy, Inspector, scene persistence | Implemented in source; Windows build/runtime verification pending |
| 3 | DirectX 12 graphics foundation and viewport | Not started |
| 4 | Runtime systems: input, audio, physics, animation, scripting | Not started |
| 5 | Asset importers, metadata, dependencies, validation and content browser | Not started |
| 6 | Advanced editor tools, docking, diagnostics and undo/redo | Not started |
| 7 | Windows x64 game build pipeline | Not started |
| 8 | Installer and portable distribution | Not started |
| 9 | Regression, stabilization, performance and release validation | Not started |

## Phase 2 implementation

- Project create/open/save through native file dialogs.
- Versioned project manifest with a project GUID and relative paths.
- Asset scan with persistent path-to-GUID index.
- Scene create/open/save through versioned scene files.
- Entity world with typed component pools and Transform component.
- Hierarchy tree and editable name/position Inspector.
- File and Entity menus wired to these systems.

## Verification boundary

The source has been committed, but no MSVC build, Windows runtime test, or automated test suite has been run in this environment. Phase 2 remains pending platform verification until those checks are performed on Windows 10/11 x64.

## GPlatform level architecture and canonical placement

- **Canonical system location:** `Levels/` is the sole official home for every system, subsystem, feature module, or future addition that belongs to one of GPlatform's defined level domains. Place it under its owning `Levels/Level_N_.../` directory and module; never create a parallel authoritative implementation elsewhere.
- **Narrow exception:** content may remain outside `Levels/` only when it is genuinely repository-wide infrastructure or project governance/documentation that does not belong to any system/domain represented by the Levels hierarchy. Convenience, historical location, or cross-level consumption alone is not an exception.
- **Dependency direction:** systems may consume same-level systems through explicit acyclic public contracts and all lower-level systems through their published contracts. They must not depend on higher levels.
- **Upward impact:** lower-level contract changes can directly affect higher-level consumers. Record affected consumers, compatibility expectations, migration notes, and verification evidence.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
