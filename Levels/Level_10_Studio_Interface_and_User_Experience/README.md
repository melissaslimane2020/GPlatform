# Level 10 — Studio Interface and User Experience Systems

## Purpose

Level 10 defines GPlatform's application-facing studio interface and user
experience layer. It makes the capabilities provided by the lower levels
discoverable, understandable, accessible, and operable through coherent
desktop and Android application experiences.

This level owns the shared studio shell, navigation, workspace composition,
interaction patterns, presentation state, and user-facing workflows. It
coordinates access to lower-level systems through explicit application
contracts; it does not reimplement their domain logic or take ownership of
their data.

This directory establishes architectural ownership and boundaries. It does
not claim that the complete studio UI, every panel, or every workflow is
already implemented.

## Ownership and scope

Level 10 is responsible for:

- **Application shell and navigation:** application window structure, menus,
  toolbars, navigation surfaces, status areas, workspace switching, and
  consistent application-level commands.
- **Studio workspace composition:** dockable panels, tabs, split views,
  floating tools, panel visibility, workspace presets, and layout restoration.
- **Feature discovery and workflow entry points:** coherent access to project
  and asset management, scene editing, content creation, rendering controls,
  game execution, audio production, video editing, and screen recording.
- **Interaction and command routing:** user gestures, shortcuts, menus,
  command enablement, contextual actions, focus rules, validation feedback,
  and dispatch to the owning subsystem through stable contracts.
- **Context-sensitive presentation:** selection-aware inspectors, property
  views, contextual tool options, notifications, progress, and actionable
  error presentation without duplicating authoritative domain state.
- **User preferences and presentation state:** themes, language, layout,
  panel arrangement, recent workspaces, accessibility preferences, and
  versioned UI settings. Project and asset data remain owned by their
  respective lower-level systems.
- **Consistent design system:** reusable visual tokens, typography, spacing,
  icons, controls, interaction states, and documented component behavior.
- **Accessibility and input modalities:** keyboard navigation, focus
  visibility, screen-reader semantics where supported, scalable UI,
  contrast, localization-ready text, and mouse, touch, and keyboard workflows.
- **Desktop and Android adaptation:** responsive layouts and platform-specific
  interaction conventions while preserving consistent concepts and
  capabilities. Unsupported platform features must be identified honestly.
- **Feedback and operational visibility:** progress indicators, task status,
  confirmations, warnings, diagnostics summaries, and clear recovery paths.
- **UI lifecycle and state restoration:** workspace initialization, view
  lifecycle, safe teardown, session restoration, and graceful handling when a
  subsystem is unavailable or still loading.
- **Documentation and UI verification:** interaction specifications,
  navigation maps, accessibility checks, UI-level tests, and workflow
  validation as implementations are introduced.

## Boundaries with other levels

- **Level 1 — Foundation** owns shared runtime services such as events,
  configuration, logging, jobs, and resource primitives. Level 10 consumes
  these services through supported interfaces; it does not redefine them.
- **Level 2 — Project, Asset, and Content Management** owns project and asset
  identity, storage, registry, import, and content lifecycle. Level 10 presents
  those operations and their results without creating a competing registry.
- **Level 3 — 3D World and Scenes** owns world and scene data. Level 10 presents
  scene navigation and editing entry points but does not become the scene
  model or mutate scene state outside Level 3 contracts.
- **Level 4 — 3D Content Creation and Editing** owns 3D authoring operations.
  Level 10 hosts and presents tools; geometry, topology, sculpting, and
  authoring semantics remain with Level 4.
- **Level 5 — Rendering and 3D Engine** owns rendering, GPU resources, and
  frame presentation. Level 10 displays rendered views and exposes supported
  rendering settings without implementing a second render pipeline.
- **Level 6 — Game Runtime and Execution** owns game sessions, simulation,
  gameplay, and runtime lifecycle. Level 10 provides controls and status
  presentation but does not own simulation state or game-loop behavior.
- **Level 7 — Audio Engine and Audio Workstation** owns audio processing,
  devices, DSP, mixing, and audio workstation behavior. Level 10 presents its
  workflows and controls through Level 7 contracts.
- **Level 8 — Video Editing Studio** owns media timelines, editing,
  compositing, grading, preview, and video export. Level 10 provides the
  application shell and workspace hosting; it does not duplicate the editor's
  timeline or media-processing engine.
- **Level 9 — Screen Recording and Content Creation** owns capture sources,
  recording sessions, synchronization, encoding, and recording finalization.
  Level 10 presents recording controls and session feedback without
  implementing capture or encoding.

## Dependency direction and composition

- Level 10 may consume public contracts from Levels 1 through 9.
- Levels 1 through 9 must not depend on Level 10 or import its UI components.
- Domain operations remain implemented and validated by their owning levels;
  the UI invokes them through explicit application-facing interfaces.
- Cross-level workflows are coordinated by an application composition layer
  at Level 10 or by a separately defined host boundary, without moving domain
  ownership into the UI.
- UI presentation state must not become the authoritative storage for project,
  scene, asset, recording, audio, video, or gameplay data.
- Circular dependencies are forbidden.

## Architectural invariants

1. Every visible command must map to a real supported operation or be clearly
   marked unavailable; decorative controls must not imply functionality.
2. Domain validation and business rules remain authoritative in the owning
   subsystem. UI validation improves feedback but cannot replace them.
3. Long-running operations must expose progress, cancellation where supported,
   and meaningful failure information without blocking the main UI thread.
4. UI state and domain state have explicit ownership and synchronization rules.
5. Workspace layouts and preferences are versioned and restored safely;
   invalid or obsolete settings must fall back without corrupting project data.
6. Keyboard, pointer, and touch interactions must follow consistent focus,
   shortcut, and accessibility behavior.
7. Desktop and Android differences are capability-driven and visible rather
   than silently represented as equivalent functionality.
8. Errors, permissions, unavailable devices, and unsupported operations must
   be communicated accurately with actionable recovery guidance.
9. The UI must not bypass subsystem APIs by directly manipulating internal
   implementation details or private storage.
10. Closing a panel or workspace must not silently discard domain work;
    unsaved-change handling is delegated to the relevant document/workflow.
11. UI composition must remain modular so individual studios can evolve
    without forcing unrelated subsystems to depend on each other.
12. Automated UI checks and accessibility verification must be added alongside
    concrete UI implementations; documentation alone is not test coverage.

## Implemented module inventory and execution status

The directory is not an empty architectural placeholder. The repository currently contains the following ten concrete Level 10 modules. The status below is based on checked-in public headers, implementation files, module documentation, build definitions, and test sources. A source file or registered test is evidence of implementation or coverage, not proof that a build or test run has passed.

### System 86 — Editor UI (`EditorUI/`)

**Implemented**
- The `GPlatformEditorUI` static target builds `CreatorStudioWindow.cpp` and `EditorPanels.cpp`, with public editor headers.
- Editor panels provide the current Windows editor presentation, including scene hierarchy and inspector refresh, selection-aware editing, asset-browser presentation, and Creator Studio entry points.
- The module exposes edit-transaction support and has an editor edit-isolation regression test registered by the root build.

**Remaining**
- A unified application shell with complete global menus/navigation, reusable workspace docking and layout persistence is not established by this module's current file set.
- Dedicated UI interaction coverage beyond edit isolation, accessibility verification, and a non-Windows/Android presentation implementation remain outstanding.

### System 89 — Content Browser (`ContentBrowser/`)

**Implemented**
- `MediaLibraryService` implements project-scoped import, rename, move, copy, soft-delete/trash, trash listing and restore operations, with registry refresh and no-overwrite/path-boundary safeguards.
- `EditorPanels` connects the service to the editor asset browser and provides registry-backed search, type filtering, sorting, asset operations and trash restoration.
- `ContentBrowserTests.cpp` is registered as `GPlatform.ContentBrowser` in the root test configuration.

**Remaining**
- The checked-in tests cover the service/file-operation layer; dedicated end-to-end interaction tests for the editor browser, including failure and recovery feedback, are still needed.
- A non-Windows/Android browser presentation is not present in this module.

### System 90 — Audio Editor Window (`AudioEditorWindow/`)

**Implemented**
- A public Win32 window API and a dedicated `GPlatformAudioEditorWindow` target are present.
- The implementation provides the Audio Editor desktop window, asset selection, waveform editing, mixer/DSP controls, automation UI and preview integration.
- Preview-voice lifetime and per-source transport behavior are consumed from Level 7 rather than reimplemented in Level 10.

**Remaining**
- No dedicated Audio Editor Window test source/target is present in this module; window lifecycle, control interaction, preview failure and teardown need focused automated coverage.
- A non-Windows/Android presentation and integration into a general dockable workspace are not established here.

### System 92 — World Editor Window (`WorldEditorWindow/`)

**Implemented**
- A public window API and the `GPlatformWorldEditorWindow` Win32 target are present.
- The workspace supports isolated multi-world editing, world lifecycle controls, entity creation/deletion/renaming, transform edits, hierarchy parenting, subtree enable/disable, active-scene import, apply-back, snapshot save/load and world validation.
- Scene, ECS, persistence and hierarchy authority remains in the owning lower-level systems.

**Remaining**
- The module contains no dedicated World Editor Window test source/target. UI lifecycle, multi-world isolation, apply-back, snapshot failure and stale-selection behavior need focused regression coverage.
- A non-Windows/Android window implementation and reusable docking/workspace hosting are not present.

### World Hierarchy (`Hierarchy/`)

**Implemented**
- `WorldHierarchyManager` exposes root, parent/child, ancestor/descendant, ancestry and depth queries; reparent/detach, sibling ordering, subtree enable/disable and destruction; effective enabled-state evaluation; and structural validation.
- It operates on Level 3's authoritative World parent/child indices instead of maintaining a duplicate graph.
- `WorldHierarchyManagerTests.cpp` is registered as `GPlatform.WorldHierarchy`.

**Remaining**
- This module supplies the hierarchy API, not a standalone hierarchy panel. The editor tree presentation currently resides in `EditorUI`; an explicit, tested adapter from that presentation to `WorldHierarchyManager` remains to be established.
- Dedicated UI interaction and accessibility tests for hierarchy selection/reparenting are not present.

### Scene Change History (`SceneChangeHistory/`)

**Implemented**
- The header-only `SceneChangeHistory` supports reversible commands, grouped batches, deterministic undo/redo, redo-branch invalidation, bounded in-memory history, saved/modified state and compensation when a batch fails.
- A standalone interface target and focused behavioral tests are registered through the module CMake configuration.

**Remaining**
- The history is intentionally in-memory. Durable history/audit persistence is not implemented by this module.
- Editor and scene-editing contexts still need explicit, verified adoption of this API so their visible undo/redo commands operate through the same history contract.

### System 93 — Theme System (`ThemeSystem/`)

**Implemented**
- The shared theme foundation provides palette, typography and layout metrics, theme change sets/dispatch, token registry and ThemeManager integration.
- It builds as `GPlatformThemeSystem` and has theme, layout and token test targets.
- Widget-style resolution and Win32 adaptation are delegated to System 96.

**Remaining**
- The current implementation is a Windows-oriented foundation. Additional platform adapters and verified cross-platform presentation behavior are not present.
- Broader application-level accessibility, localization and theme propagation workflows need end-to-end verification beyond the foundation tests.

### System 94 — Theme Designer (`ThemeDesigner/`)

**Implemented**
- The native designer workspace and transactional model support theme-token and widget-style editing, undo/redo, validation, comparison, save/export/preset operations and isolated live preview with commit/cancel.
- Dedicated designer and preview test targets are defined and linked to the shared Theme System.

**Remaining**
- Automated tests for the complete native interaction workflow and its integration into application-wide workspace/navigation remain necessary; the current tests are module-level.
- A non-Windows/Android designer UI is not present.

### System 95 — Theme Profiles & Repository (`ThemeProfilesRepository/`)

**Implemented**
- The repository supports profile snapshot capture, validation/restoration, persistent profile metadata and manifest/active-profile state, create/rename/duplicate/delete/activate, import/export and integrity/recovery operations.
- A profile-management dialog, standalone build target and repository/persistence tests are present.

**Remaining**
- Dedicated automated interaction tests for the native management dialog and full application-level profile switching/restart workflows remain outstanding.
- A non-Windows/Android profile-management presentation is not present.

### System 96 — Widget Styling Engine (`WidgetStylingEngine/`)

**Implemented**
- The engine provides per-widget style definitions/patches, widget-state resolution and keyed state storage.
- The Win32 adapter handles HWND-tree attachment, logical widget-key resolution, native color messages, owner-draw/custom-draw controls and GDI resource lifecycle.
- Separate engine and Win32 adapter test targets are defined.

**Remaining**
- The checked-in native adapter is Win32-specific; adapters for other platforms are not present.
- Accessibility semantics and consistent rendering/input behavior across non-Windows controls require platform implementations and verification.

## Cross-module work still outstanding

The concrete modules above do not amount to a complete studio shell. The following Level 10 responsibilities remain cross-cutting work rather than verified, complete modules:

- A unified application shell and global navigation/menu/toolbar/status composition.
- A reusable docking, tabbing, split-view, floating-panel and workspace-preset/layout-restoration system.
- A single application-level command registry/router and consistent shortcut, focus and contextual-command policy.
- Explicit lifecycle and state-restoration coordination across editor windows and feature workspaces.
- Consistent notification, progress, cancellation and actionable error presentation across long-running lower-level operations.
- A documented desktop/Android capability matrix and the missing platform-specific UI adapters.
- Systematic keyboard, touch, screen-reader, focus, contrast, scaling and localization verification.
- End-to-end UI tests spanning real user workflows and lower-level subsystem contracts.

## Implementation and verification status

Level 10 therefore contains implemented and build-integrated Windows UI modules, service/API modules, and focused test sources. It is not merely an architectural directory. At the same time, the presence of implementations and CMake test registrations must not be reported as a successful build or passing test run. The root application currently rejects non-Windows editor builds; only the separately configured audio-only path is described as cross-platform. The outstanding work above must remain visible until implemented and verified.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 10 may depend on systems in Level 10 and all lower levels (Levels 1 through 9). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.

## Android game export workflow

[AndroidGameExportUI](AndroidGameExportUI/README.md) is the Level 10 presentation/process boundary for Android export. It invokes the implemented Level 2 manifest-driven Gradle project generator, presents its machine-readable readiness report, and opens Android Studio only after explicit user action. The menu-driven process workflow is integrated: package extraction, Android manifest composition, Gradle project generation and explicit Android Studio opening are available as separate actions.
