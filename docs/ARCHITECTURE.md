# GPlatform Architecture

## Platform contract

GPlatform is a native Windows Desktop product targeting Windows 10 x64 and Windows 11 x64. The supported toolchain is Visual Studio 2022 (MSVC), C++20, CMake, and the Windows SDK. Non-Windows configuration is rejected by the root CMake project.

## Implemented systems

- Core services, scene ECS, project manifests, asset registry and versioned scene serialization.
- Win32 Editor with Hierarchy/Inspector panels and interactive D3D11 modeling viewport.
- Runtime facade with project/scene loading, Play/Stop, fixed-step gameplay, input contexts and host-provided rendering.

## Runtime, renderer and host boundaries

CMake now defines the runtime, shared D3D11 platform core, renderer and host targets:

- GPlatformRuntime owns scene, project, asset registry, the editor-independent OBJ/MTL/WIC, native .gpmesh and optional Assimp FBX/glTF/GLB import pipeline, gameplay/session and the public GameRuntime facade. It has no Editor, WinMain or D3D11 dependency.
- GPlatformD3D11RenderCore owns the shared D3D11 device, immediate context, swap chain, back-buffer render target, depth texture/view/state, frame begin/clear/viewport setup, resize and presentation lifecycle. It also provides checked creation helpers for buffers, textures and shader-resource views. Both Editor and Runtime use this same implementation.
- GPlatformD3D11SceneRenderer owns reusable scene shaders, grid geometry, material bindings, preview/model GPU buffers and the texture cache. It renders into a caller-prepared frame and has no editor interaction or HWND ownership.
- GPlatformD3D11RuntimeRenderer is a D3D11 runtime host renderer that composes the shared core, scene renderer and RuntimeAssetResolver; it has no dependency on EditorPanels, D3D11Viewport or editor window code.
- GPlatformPlayer is a standalone Win32 host. It loads a .gproj or .gscene, creates an InputSystem, starts GameRuntime, forwards window input and renders through GPlatformD3D11RuntimeRenderer.

The editor's D3D11Viewport owns camera navigation, window/input handling, picking, selection, gizmos and modeling interaction. It delegates scene rendering, shader/material setup, grid drawing and preview/model GPU resources to GPlatformD3D11SceneRenderer. Editor-only overlays remain in the viewport. The viewport and Player use the same D3D11RenderCore frame lifecycle; the core remains unaware of scenes and editor tools.

The Player resolves ModelComponent, MaterialComponent and TextureComponent GUIDs through GameRuntime and AssetRegistry. OBJ/MTL/WIC and native .gpmesh assets are imported by the runtime pipeline; FBX/glTF/GLB use Assimp when installed, including external and embedded diffuse images through WIC. The D3D11 scene renderer caches GPU buffers, materials and textures, applies per-entity material/texture overrides, and releases stale resources when scene references or project identity change. Scene format v4 persists independent material and texture references while remaining backward compatible with versions 1–3. Interchange formats require the Assimp vcpkg dependency declared in vcpkg.json. The GPlatformCooker utility creates versioned `.gpack` archives from the project manifest, all Assets files and Scenes, and safely extracts archives into a portable project folder. Run `GPlatformCooker cook <project.gproj> <output.gpack>` and `GPlatformCooker extract <input.gpack> <output-directory>`; then open the extracted `.gproj` with GPlatformPlayer. The package archive is a transport/cooked-content container, not a self-contained executable.

Build with Visual Studio 2022 and vcpkg (the repository manifest installs Assimp for FBX/glTF/GLB import):

    cmake -S . -B build -A x64 -DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%/scripts/buildsystems/vcpkg.cmake
    cmake --build build --config Release --target GPlatform GPlatformPlayer GPlatformCooker

Cook and extract a project package:

    build/Release/GPlatformCooker.exe cook path/to/Game.gproj path/to/Game.gpack
    build/Release/GPlatformCooker.exe extract path/to/Game.gpack path/to/ExportedGame

Open `ExportedGame/Game.gproj` with GPlatformPlayer. The archive preserves `.gplatform-assets` so scene GUID references remain stable.

The editor remains available as the GPlatform target. Build and test execution must be performed on Windows with Visual Studio 2022 and the Windows SDK.

## Follow-up work

- Add dependency-pruned cooking and a self-contained executable installer; current `.gpack` packages include the project manifest, all project assets and scenes.
- Add gameplay physics, audio, animation, scripting and runtime UI.
- Add game export, dependency collection and packaging.
- Implement the planned DirectX 12 backend.

## Consuming GPlatformRuntime as an installed library

`GPlatformRuntime` is a standalone CMake library target within the repository and can be built without building the editor executable:

    cmake --build build --config Release --target GPlatformRuntime

To create a relocatable SDK-style installation containing the static library, public headers, CMake target export, package configuration and version file:

    cmake --install build --config Release --prefix C:/GPlatformRuntime

An external Windows x64 CMake project can then consume the installed library without adding the GPlatform source tree or editor targets:

```cmake
find_package(GPlatformRuntime CONFIG REQUIRED)
target_link_libraries(MyGame PRIVATE GPlatform::Runtime)
```

The package configuration resolves the required Assimp dependency, and the exported target carries the Windows system-library requirements. The installed public headers retain their `GPlatform/...` include paths. The package is relocatable; consumers should use the install prefix rather than hard-coded paths to the repository.

The package is Windows/MSVC x64 and C++20, matching the engine's current platform contract. The root project still performs the repository-wide Windows toolchain checks; the standalone property here is the separately buildable and installable runtime target and its independent consumer interface, not a claim of cross-platform support.

### Runtime lifecycle and host services

`GameRuntime` exposes a small host-facing service context. Initialize it with an optional configuration file; the file uses the same `key = value` format as the core configuration service:

```cpp
GPlatform::Runtime::GameRuntime runtime;
if (!runtime.Initialize("Game/runtime.cfg"))
    return EXIT_FAILURE;

runtime.Config().Set("game.difficulty", "normal");
auto& events = runtime.Events();
auto& resources = runtime.Resources();

const auto subscription = events.Subscribe<
    GPlatform::Runtime::GameRuntimeStateChangedEvent>(
        [](const auto& change) {
            // Observe lifecycle transitions without owning the runtime.
        });

auto context = runtime.GetContext();
// context exposes references to configuration, events and resources,
// plus the currently active input and scene when available.

runtime.Shutdown(); // persists the configuration when a path was supplied
```

The runtime owns its event bus, configuration and resource manager. Resource-load notifications use that same event bus. `RuntimeContext` is a non-owning view and must not outlive its `GameRuntime`. State-change observers are isolated from lifecycle transitions: an observer exception does not interrupt initialization, start, stop or shutdown.

## GPlatform level architecture and canonical placement

- **Canonical system location:** `Levels/` is the sole official home for every system, subsystem, feature module, or future addition that belongs to one of GPlatform's defined level domains. Place it under its owning `Levels/Level_N_.../` directory and module; never create a parallel authoritative implementation elsewhere.
- **Narrow exception:** content may remain outside `Levels/` only when it is genuinely repository-wide infrastructure or project governance/documentation that does not belong to any system/domain represented by the Levels hierarchy. Convenience, historical location, or cross-level consumption alone is not an exception.
- **Dependency direction:** systems may consume same-level systems through explicit acyclic public contracts and all lower-level systems through their published contracts. They must not depend on higher levels.
- **Upward impact:** lower-level contract changes can directly affect higher-level consumers. Record affected consumers, compatibility expectations, migration notes, and verification evidence.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
