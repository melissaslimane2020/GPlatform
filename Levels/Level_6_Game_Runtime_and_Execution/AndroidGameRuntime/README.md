# Android Game Runtime (Level 6)

AndroidGameRuntime is the Level 6 platform host for running GPlatform games as native Android applications. It adapts Android lifecycle, surface, input, storage, and application services to the existing platform-neutral game-session/runtime contracts.

## Ownership
- Level 6 owns game-session lifecycle, simulation, gameplay execution, and runtime orchestration.
- Level 5 owns Vulkan/OpenGL ES rendering and GPU resource lifetimes.
- Level 2 owns project assets, cooking, package identity, and storage/import/export contracts.
- Level 7 owns audio processing and audio-device backends.
- Level 10 owns editor/studio presentation and export workflow UI.

## Planned components
- `AndroidHost/`: native application entry and runtime composition.
- `AndroidApplication/`: Android application/Activity integration boundary.
- `AndroidInput/`: touch, key, controller, and semantic gameplay input adaptation.
- `AndroidWindow/`: native surface/window ownership and resize notifications.
- `AndroidLifecycle/`: foreground/background, pause/resume, surface loss/recreation, and shutdown coordination.
- `AndroidStorage/`: app-private save/cache access and asset URI integration through Level 2 contracts.
- `AndroidServices/`: capability-aware access to platform services.

## Invariants
- The host must call the existing runtime/session contracts; it must not introduce a second game loop or duplicate simulation state.
- Android callbacks must not perform blocking asset I/O or GPU work on the UI thread.
- Surface destruction invalidates presentation resources; Level 5 owns renderer resource recreation.
- Input is translated to semantic actions before gameplay consumes it.
- Unsupported services are reported as unavailable, not simulated.

## Status
This is the initial architecture boundary. It is not yet integrated into the top-level build, GameActivity, or a working Android player. End-to-end runtime support requires device builds and tests.
