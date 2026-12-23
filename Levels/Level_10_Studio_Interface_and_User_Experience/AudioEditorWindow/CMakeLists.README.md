# AudioEditorWindow — CMakeLists.txt Engineering Contract

> **Document type:** Build-system architecture and acceptance specification  
> **Owner:** Level 10 — Studio Interface and User Experience  
> **System:** System 90 — Audio Editor Window  
> **Applies to:** `CMakeLists.txt` in this directory  
> **Status:** Defines the required production contract. It is not a claim that every requirement is already implemented or tested.

---

## 1. Purpose and authority

This document defines what the AudioEditorWindow CMake build description must guarantee. It is deliberately normative: it describes the required target, dependency boundaries, compile environment, platform libraries, test integration, and failure behavior—not a line-by-line explanation of the current CMake file.

The CMake file is the build-system boundary for the Level 10 Audio Editor presentation adapter. It must produce a reusable, correctly configured target while preserving the ownership boundary between the editor UI and the audio systems.

The authoritative source locations are:

- Level 10 presentation module: `Levels/Level_10_Studio_Interface_and_User_Experience/AudioEditorWindow/`
- Level 7 audio systems and workstation model: `Levels/Level_7_Audio_Engine_and_Audio_Workstation/`
- Level 10 editor host and composition: `Levels/Level_10_Studio_Interface_and_User_Experience/WindowsEditorHost/`

This document supplements the AudioEditorWindow product specification. It does not replace the Level 7 Audio Workstation contracts, nor does it authorize moving audio-engine ownership into Level 10.

## 2. Product and architectural responsibility

AudioEditorWindow is a Level 10 presentation adapter. Its build target must compile and expose the editor-facing window interface, while consuming services and data contracts owned by their respective lower-level systems.

The target must not become an alternative audio engine, mixer implementation, asset registry, session store, or preview scheduler.

### 2.1 Level ownership

| Concern | Authoritative owner | AudioEditorWindow relationship |
|---|---|---|
| Audio engine, voices, device/runtime audio behavior | Level 7 audio engine systems, integrated through the runtime | Consumes runtime-facing APIs; does not own or duplicate the engine |
| Workstation session, tracks, clips, layers, markers, automation, editor-state persistence | Level 7 Workstation | Consumes its public model and store contracts |
| Project asset identity and source registration | Level 2 AssetRegistry | Reads the project-owned registry and stable asset identities |
| Preview-control adapter that depends on runtime internals | The explicitly designated integration boundary | Uses the supported adapter; does not move its implementation into a standalone Level 7 package |
| Window composition, presentation, input and visual state | Level 10 AudioEditorWindow | Owns this responsibility |
| Shared editor widgets, visual conventions and UI services | Level 10 EditorUI and the applicable theme/styling systems | Reuses shared UI infrastructure rather than cloning it |

The Creator Studio video workspace and Audio Mixer/Audio Editor workspace must remain separate user-facing workspaces with isolated presentation state. A CMake dependency must not be interpreted as permission to merge their windows, state stores, or user workflows.

### 2.2 Dependency direction

Dependencies must point from the Level 10 presentation adapter toward lower-level contracts and shared editor infrastructure. Level 7 must remain buildable without configuring Level 10, the Windows editor host, or the renderer.

The standalone audio-only build is a critical architectural constraint. AudioEditorWindow must therefore never be added to the Level 7 audio-only build graph, and Level 7 must never link back to AudioEditorWindow.

## 3. Required target contract

The directory-level CMake file must define one clearly named library target:

- Target: `GPlatformAudioEditorWindow`
- Kind: `STATIC`, unless a deliberate platform-wide packaging decision replaces it.
- Source ownership: compile the implementation sources owned by this module and no copied Level 7 implementation files.
- Consumer identity: provide a stable namespaced alias such as `GPlatform::AudioEditorWindow`.
- Language contract: explicitly require C++20 (or a newer project-approved standard) through target-level compile features rather than relying only on a global compiler default.
- Configuration: remain compatible with the repository's supported Windows/MSVC editor configuration and its global CRT, warning, and sanitizer policies.

The target must be independently linkable by its owning host and by focused tests. It must not define an application entry point or create the main editor executable.

### 3.1 Source list

Every compiled source must be owned by AudioEditorWindow and listed explicitly. Avoid broad recursive source globs: they make target membership depend on filesystem contents and can silently compile tests, generated files, or platform-inappropriate sources.

The target must not compile Level 7 implementation files directly. A Level 7 behavior belongs in a Level 7 target and is consumed through its public contract.

### 3.2 Public include contract

The target must publish only include roots required by its public headers and consumers. Build-tree and install-tree include paths should use generator expressions where the module is part of an installable package.

The public header currently exposes Windows window types, project asset types, runtime types, and scene-selection types. Therefore the build contract must be explicit about:

- Which include roots are needed by downstream translation units.
- Which dependency targets provide transitive public headers.
- Which platform macros are required to compile the public header consistently.
- Which runtime/internal headers are intentionally implementation-coupled and must not be presented as a general stable SDK.

Do not add the repository-wide `include` directory as a blanket workaround for missing ownership or missing target dependencies. Prefer linking the target that owns the required public interface.

## 4. Dependency contract

The target's direct link dependencies must be declared explicitly and classified correctly.

### 4.1 Public dependencies

A dependency is `PUBLIC` only when consumers of AudioEditorWindow need that dependency's usage requirements to compile or link their own code, or when it is part of the deliberate public target contract.

Expected architectural dependencies include:

- `GPlatformRuntime` for the runtime integration surface required by the window contract.
- `GPlatformEditorUI` for shared Level 10 editor presentation infrastructure.
- `GPlatformAudioWorkstation` for the Level 7 workstation model and persistence contract.

The final classification must be checked against actual public headers and symbols. Do not retain a dependency as `PUBLIC` merely because it happens to make a current build succeed. Conversely, do not make a required transitive consumer dependency `PRIVATE` and force downstream targets to add undocumented manual links.

### 4.2 Private platform dependencies

Win32 system libraries used only by the implementation must be `PRIVATE`. The exact set must follow actual symbol usage and the supported Windows SDK/toolchain. Examples include the common-controls, common-dialog, windowing, GDI, and COM/OLE libraries.

Do not link a system library speculatively. Do not expose Win32 implementation libraries through the public interface unless the public contract genuinely requires consumers to link them.

### 4.3 No hidden dependency resolution

The module must not:

- Search arbitrary machine directories for libraries or headers.
- Fetch or vendor dependencies during configure.
- Depend on a developer's current working directory.
- Depend on target creation order that is not represented by CMake target dependencies.
- Use global `link_libraries()` or `include_directories()` to conceal missing target declarations.
- Link to a second audio engine or a duplicate preview implementation.

If a required target is missing, configuration or generation should fail with a clear diagnostic rather than silently substituting a stub.

## 5. Compile definitions and compiler policy

Compile definitions must be scoped to the narrowest correct visibility.

- Definitions required by the public Windows-facing header must propagate consistently to consumers.
- Definitions used only by implementation sources must remain `PRIVATE`.
- Avoid repeating or contradicting definitions already supplied by the repository's platform/toolchain policy.
- Do not use a compile definition as a substitute for including the owning public header or linking the owning target.

For MSVC, the target must use the repository's agreed warning and language-conformance policy, including the appropriate warning level, standards conformance, correct `__cplusplus` reporting, and UTF-8 source handling where required by the codebase.

The target must not independently select a conflicting CRT. It must inherit the root project's selected runtime library, including the AddressSanitizer-specific policy when that profile is enabled.

Warnings-as-errors and sanitizer settings must follow the repository-wide options. The module must not weaken them locally to hide defects.

For unsupported editor platforms, fail at the owning Windows-editor boundary with an actionable message. Do not make the Level 7 portable audio package depend on Windows-only editor libraries.

## 6. Build graph and integration

The root build must configure Level 7 before the Level 10 Windows editor host consumes its audio targets. The Windows editor host owns the composition of AudioEditorWindow into the editor executable.

The directory CMake file must not independently add sibling modules, reconfigure the repository, or create another copy of the runtime or audio target.

The expected graph is conceptually:

```text
Level 2 AssetRegistry ─────────────┐
Level 6 Runtime ───────────────────┤
Level 7 AudioWorkstation/Audio ────┼──> GPlatformAudioEditorWindow
Level 10 EditorUI ─────────────────┘              |
                                                  v
                                  Level 10 WindowsEditorHost
```

This diagram expresses ownership and consumption, not a claim that every dependency is a direct link edge. The actual direct edges must remain those declared by target usage requirements.

## 7. Tests and quality gates

The CMake file must integrate tests only under the repository's explicit test-build options. Normal production configuration must not unexpectedly create test executables or run tests.

Tests must be owned by the narrowest responsible module. AudioEditorWindow tests belong here when they validate the window adapter; Workstation model and persistence tests remain in Level 7; AssetRegistry tests remain in Level 2; runtime/audio-engine tests remain with their owners.

The test strategy must cover, as applicable:

1. **Build/configuration:** target exists, public headers compile for a consumer, dependency usage requirements are complete, and unsupported platform configurations fail clearly.
2. **Unit:** conversion between user interaction and editor commands; view-state validation; selection mapping; status/error presentation adapters.
3. **Integration:** host creation and destruction; AssetRegistry identity flow; Workstation load/save; preview control through the designated runtime adapter; correct dependency composition.
4. **Lifecycle and concurrency:** closing the window with pending work; late callbacks; repeated open/close; cancellation; stale project or selection context; safe subscription cleanup.
5. **Failure recovery:** corrupt or incompatible workspace data; missing assets; failed persistence; unavailable runtime/audio device; failed preview start/stop.
6. **Security and robustness:** invalid identifiers and paths; malformed media metadata; bounded parsing; no accidental disclosure of project paths or sensitive data in diagnostics.
7. **Isolation:** AudioEditorWindow state must not leak into Creator Studio video editing or unrelated editor windows.

A test target's existence is not proof that it passes. Reports must distinguish configured, compiled, executed, passed, failed, and not-run states.

## 8. Installation and packaging

AudioEditorWindow is currently an editor-host integration target, not part of the standalone relocatable Level 7 audio package.

Therefore:

- Do not add AudioEditorWindow to the Level 7 `GPlatformAudioTargets` export set.
- Do not make the audio-only package install a Windows editor target.
- If a future standalone editor SDK is introduced, define a separate packaging design with explicit platform requirements, exported dependencies, headers, version compatibility, and consumer tests.
- Any install rules added later must be validated by installing to a clean prefix and building an external consumer that does not rely on the source tree.

## 9. Configuration-time correctness

A production-quality CMake file must be deterministic and fail early for invalid build graphs.

It must guarantee:

- Target names are unique and stable.
- Sources and include roots resolve from `CMAKE_CURRENT_SOURCE_DIR`, not from the caller's working directory.
- All direct target dependencies exist before generation.
- Public and private usage requirements are correct.
- The target compiles with the project's declared language and platform policy.
- Test options are respected.
- The target does not introduce a forbidden dependency into the audio-only graph.
- No generated or temporary build output is written into the source tree.

Use target-scoped commands. Avoid directory-global compiler flags, global definitions, and global include paths.

## 10. Expected future organization

The module may evolve while retaining one coherent target boundary. A mature organization can separate implementation files internally, for example:

- Window lifecycle and host integration.
- Timeline and waveform presentation adapters.
- Track/clip/marker/automation interaction adapters.
- Inspector and browser presentation.
- Preview transport controls.
- Workspace state and persistence coordination.
- Accessibility, keyboard routing, and command presentation.

These are logical responsibilities, not a mandate to create empty files or artificial targets. Split source files only when there is real implementation ownership and a measurable maintenance benefit.

## 11. Change protocol

Any change to this CMake file must be reviewed against the following questions:

1. Does the change preserve Level 7 as the sole owner of audio-engine and Workstation behavior?
2. Does it preserve the Level 10 boundary as a presentation adapter?
3. Are direct dependencies and their visibility justified by public headers and symbols?
4. Are Windows system libraries private unless the public contract requires otherwise?
5. Does the target inherit the repository's C++ standard, CRT, warning, and sanitizer policy?
6. Does the change preserve the standalone audio-only build?
7. Are tests gated by the correct options and owned by the correct module?
8. Does the change avoid adding AudioEditorWindow to the Level 7 audio package?
9. Are configuration and consumer failures explicit and actionable?
10. Are claims about build/test success backed by actual execution evidence?

A change that merely makes one local build pass by adding broad include paths, global definitions, duplicate sources, or unrelated libraries is not an acceptable architectural fix.

## 12. Acceptance criteria

The CMake contract is accepted only when all applicable criteria are demonstrated:

- [ ] Exactly one canonical `GPlatformAudioEditorWindow` library target is defined.
- [ ] A stable namespaced alias is available to consumers.
- [ ] C++20 (or the repository-approved newer standard) is explicit at target scope.
- [ ] Module-owned source files are listed explicitly.
- [ ] Public include requirements are complete and minimal.
- [ ] Public and private dependencies are correctly classified.
- [ ] Win32 system libraries remain private implementation dependencies.
- [ ] The target inherits root CRT, warning, and sanitizer policies.
- [ ] The Windows host consumes the target through CMake target linkage.
- [ ] The Level 7 audio-only build remains independent of Level 10.
- [ ] Level 7 Workstation remains the owner of session/workspace data and persistence.
- [ ] Tests are opt-in, correctly owned, and report actual outcomes.
- [ ] No editor target is accidentally exported by the standalone audio package.
- [ ] Clean configure/build and downstream link checks pass on the declared supported toolchain.

## 13. Evidence and truthful status

This document specifies the required design. It does not certify the present CMake file, the current implementation, or any build/test result.

A release or engineering report must identify the exact commit, toolchain, generator, configuration, options, commands, and test results used. If the Windows/MSVC environment was unavailable, state that the build was not executed. Never infer successful compilation or runtime behavior from a successful file upload or from the presence of CMake target declarations.

---

**Governing principle:** CMake must encode the real architecture—not compensate for missing ownership, hide broken dependencies, or imply capabilities that have not been implemented and verified.
