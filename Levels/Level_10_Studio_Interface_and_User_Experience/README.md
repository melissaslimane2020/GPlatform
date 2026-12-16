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

## Suggested internal areas

These are architectural areas, not claims that corresponding modules already
exist:

- Application Shell, Menus, and Global Navigation
- Workspace and Docking/Layout Manager
- Design System and Reusable UI Components
- Command Registry, Routing, and Shortcut Manager
- Context, Selection, and Inspector Presentation
- Project and Asset Browser Presentation
- Scene and 3D Editor Workspace Hosting
- Audio, Video, and Screen-Recording Workspace Hosting
- Game Runtime Controls and Status Presentation
- Notifications, Progress, Diagnostics, and Error UX
- Preferences, Themes, Localization, and UI State Persistence
- Accessibility and Input-Modality Support
- Desktop and Android UI Adaptation
- UI Automation, Interaction Tests, and Accessibility Validation

## Implementation status

This level is introduced as an architectural directory and scope document.
Concrete application shell components, design-system widgets, workspace
management, command routing, platform-specific UI, accessibility support,
build targets, and tests must be added only when their implementations are
established and verified.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 10 may depend on systems in Level 10 and all lower levels (Levels 1 through 9). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
