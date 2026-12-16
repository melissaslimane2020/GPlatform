# GPlatform Levels

This directory is the central build and dependency boundary for GPlatform's
level-based architecture.

## Levels

- **Level_1_Foundation** — shared engine infrastructure required by every higher
  level. It contains eight build modules: CoreEngineRuntime, JobSystem, EventBus,
  MemoryResources, Configuration, LoggingDiagnostics, TracingProfiling, and
  DependencyGraph.
- **Level_2_Project_Asset_Content_Management** — project lifecycle, asset
  organization, import, processing, registry, references, and content workflows.
- **Level_3_3D_World_and_Scenes** — the 3D world and scene foundation: world
  representation, scene composition, spatial organization, transforms,
  environment structure, and the runtime-facing scene/world model.
- **Level_4_3D_Content_Creation_and_Editing** — authoring and editing tools for
  creating the 3D objects, meshes, and content that are placed into scenes.
- **Level_5_Rendering_and_3D_Engine** — the runtime graphics and rendering layer
  that transforms scene and 3D content data into frames displayed on screen,
  including GPU resource representation, render pipelines, shaders, lighting,
  render targets, post-processing, and final presentation.
- **Level_6_Game_Runtime_and_Execution** — the game execution layer that turns
  authored worlds into active game sessions through the game loop, simulation,
  gameplay behavior and rules, input routing, runtime state, and lifecycle
  orchestration.
- **Level_7_Audio_Engine_and_Audio_Workstation** — the dedicated audio
  production and runtime-audio subsystem, including device/backend management,
  real-time playback and mixing, DSP processing, spatial audio, audio content
  preparation, multitrack workstation authoring, automation, recording, and
  export workflows.
- **Level_8_Video_Editing_Studio** — the independent video-editing and
  post-production subsystem, with its own media timeline, edit model,
  playback/preview engine, decoding and frame processing, compositing and
  effects, color pipeline, audio synchronization, and export/render pipeline.
- **Level_9_Screen_Recording_and_Content_Creation** — the screen and window
  capture and recording subsystem, including capture sessions, frame timing,
  audio acquisition, encoding/muxing, creator overlays, annotations, output
  validation, and handoff to the asset and video-editing workflows.
- **Level_10_Studio_Interface_and_User_Experience** — the application-facing
  studio shell and UX layer, including navigation, workspace composition,
  dockable panels, command routing, preferences, accessibility, and coherent
  desktop and Android interaction patterns.
- **Level_11_Control_Commands_and_Automation** — the command-driven control
  and cross-subsystem automation layer, including command schemas and
  discovery, interpretation, parsing, target resolution, validation, execution
  planning, orchestration, reversible-operation history, workflow graphs,
  triggers, scheduling, governance, and execution observability.

A level directory is introduced only with an explicit architectural scope and
documentation. Concrete modules, build targets, public APIs, and verification
coverage are added as their implementations are established; a directory does
not claim that those systems already exist.

## Dependency direction

- Level 1 must not depend on Level 2 or any higher level.
- Level 2 may depend on Level 1.
- Level 3 may depend on Levels 1 and 2.
- Level 4 may depend on Levels 1, 2, and 3.
- Level 5 may depend on Levels 1, 2, 3, and 4.
- Level 6 may depend on Levels 1, 2, 3, 4, and 5.
- Level 7 may depend on Levels 1 through 6 through explicit public contracts.
- Level 8 may depend on Levels 1 through 7 through explicit public contracts.
- Level 9 may depend on Levels 1 through 8 through explicit public contracts.
- Level 10 may depend on Levels 1 through 9 through explicit public contracts.
- Level 11 may depend on Levels 1 through 10 through explicit public contracts.
- Each subsequent level may depend only on itself and lower levels.
- Lower levels must not depend on higher levels; integrations between higher
  levels must preserve ownership boundaries and use dependency inversion or
  host/application composition where needed.
- Circular dependencies are forbidden.

## Build integration

The root CMake project adds the existing implementation libraries and then
composes them through `GPlatform::Level1::Foundation`. The editor, player, and
cooker link this aggregate. Individual modules expose namespaced targets under
`GPlatform::Level1::`; implementation files and public include paths remain in
their existing locations until a reviewed migration can preserve compatibility.

See [Level 1 Foundation](Level_1_Foundation/README.md),
[Level 2 Project and Asset Content Management](Level_2_Project_Asset_Content_Management/README.md),
[Level 3 3D World and Scenes](Level_3_3D_World_and_Scenes/README.md),
[Level 4 3D Content Creation and Editing](Level_4_3D_Content_Creation_and_Editing/README.md),
[Level 5 Rendering and 3D Engine](Level_5_Rendering_and_3D_Engine/README.md),
[Level 6 Game Runtime and Execution](Level_6_Game_Runtime_and_Execution/README.md),
[Level 7 Audio Engine and Audio Workstation](Level_7_Audio_Engine_and_Audio_Workstation/README.md),
[Level 8 Video Editing Studio](Level_8_Video_Editing_Studio/README.md),
[Level 9 Screen Recording and Content Creation](Level_9_Screen_Recording_and_Content_Creation/README.md),
[Level 10 Studio Interface and User Experience](Level_10_Studio_Interface_and_User_Experience/README.md),
and [Level 11 Control Commands and Automation](Level_11_Control_Commands_and_Automation/README.md)
for their current module boundaries and ownership scopes.

## GPlatform level architecture and canonical placement

- **Canonical system location:** `Levels/` is the sole official home for every system, subsystem, feature module, or future addition that belongs to one of GPlatform's defined level domains. Place it under its owning `Levels/Level_N_.../` directory and module; never create a parallel authoritative implementation elsewhere.
- **Narrow exception:** content may remain outside `Levels/` only when it is genuinely repository-wide infrastructure or project governance/documentation that does not belong to any system/domain represented by the Levels hierarchy. Convenience, historical location, or cross-level consumption alone is not an exception.
- **Dependency direction:** systems may consume same-level systems through explicit acyclic public contracts and all lower-level systems through their published contracts. They must not depend on higher levels.
- **Upward impact:** lower-level contract changes can directly affect higher-level consumers. Record affected consumers, compatibility expectations, migration notes, and verification evidence.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
